#!/bin/bash

# Copyright (c) 2026 Google LLC. All rights reserved.
# SPDX-License-Identifier: BSD-2-Clause OR GPL-2.0-only

###############################################################################
# Helper script to build and install the Intel Rendezvous (RV) kernel module
# (/dev/rv) and Google Cloud's libfabric-gcp (with the gprov meta-provider,
# verbs;ofi_rxm, and psm3 RV support) on Google Cloud H4D instances
# (Rocky Linux 8 / Rocky Linux 9).
#
# Usage:
#   curl -fsSL https://raw.githubusercontent.com/GoogleCloudPlatform/libfabric-gcp/release/v2.6-gcp/contrib/gcp/install_gprov.sh | bash
#
# Optional flags:
#   --no-rv            Skip building and installing the RV kernel module
#   --prefix <dir>     Install prefix for libfabric (default: /opt/libfabric)
#   --version <ref>    libfabric-gcp git tag/ref (default: v2.6.0gcp1.0)
###############################################################################

set -euo pipefail

usage() {
	cat <<'EOF'
Install the Intel Rendezvous (RV) kernel module (/dev/rv) and Google Cloud's
libfabric-gcp (with the gprov meta-provider, verbs;ofi_rxm, and psm3 RV support)
on Google Cloud H4D instances (Rocky Linux 8 / Rocky Linux 9).

Usage:
  curl -fsSL https://raw.githubusercontent.com/GoogleCloudPlatform/libfabric-gcp/release/v2.6-gcp/contrib/gcp/install_gprov.sh | bash
  curl -fsSL https://raw.githubusercontent.com/GoogleCloudPlatform/libfabric-gcp/release/v2.6-gcp/contrib/gcp/install_gprov.sh | bash -s -- [options]

Options:
  --no-rv            Skip building and installing the RV kernel module
  --prefix <dir>     Install prefix for libfabric (default: /opt/libfabric)
  --version <ref>    libfabric-gcp git tag/ref (default: v2.6.0gcp1.0)
  -h, --help         Show this help message
EOF
}

LIBFABRIC_REPO="https://github.com/GoogleCloudPlatform/libfabric-gcp.git"
LIBFABRIC_VERSION="v2.6.0gcp1.0"
PREFIX="/opt/libfabric"

# Aligned with GoogleCloudPlatform/irdma-idpf-oot hpc/rl810_rv_install.sh
IEFS_KERNEL_UPDATES_VERSION="c9be17c"
IEFS_CHERRY_PICK_COMMITS=(
	"8c31582ade608d2927d7faddb35d557fe25fa6f7" # PR #9: skip freeing MR cache entries on insert / prefer active
	"18fab5f01e6f32da901e6fbeef8ad1384ee5373e" # PR #11: clear sconn when kref_get_unless_zero() fails
	"ddb545e78a4fcb1eadcd110b7b1e70895c1d5ae9" # PR #13: avoid dereferencing event->element.qp in rv_cq_event()
	"7243eed5bfae3eac4718477addd7621c7045c079" # PR #14: ignore stale QP completions in rv_{rq,sq}_drain_done()
	"ffa1e497d3bbea5adcfebf368fabcdb63f66aa10" # PR #12: check sconn->cm_id before ib_send_cm_dreq()
	"c934ff2b82a05c051ad3168298d39e63a76e35ad" # PR #15: fix races between QP async drain timeout and late drain CQEs
)

# Temporary out-of-tree patches for iefs-kernel-updates until merged upstream.
# Applied in order after IEFS_CHERRY_PICK_COMMITS.
IEFS_OOT_PATCHES=(
	"0001-do-update-makerpm-exit-nonzero-on-missing-compat.patch" # PR #17: exit non-zero when compat/<distro> is missing
	"0002-compat-add-RH98-and-RH99-support.patch" # PR #18: RH98/RH99 compat + ib_dmah in reg_user_mr
)
IEFS_PATCH_BASE_URL="${IEFS_PATCH_BASE_URL:-https://raw.githubusercontent.com/GoogleCloudPlatform/libfabric-gcp/release/v2.6-gcp/contrib/gcp/patches/iefs-kernel-updates}"

INSTALL_RV=true
while [[ $# -gt 0 ]]; do
	case "$1" in
		--no-rv)
			INSTALL_RV=false
			shift
			;;
		--prefix)
			if [[ $# -lt 2 ]]; then
				echo "ERROR: --prefix requires a directory argument" >&2
				exit 1
			fi
			PREFIX="$2"
			shift 2
			;;
		--version)
			if [[ $# -lt 2 ]]; then
				echo "ERROR: --version requires a git ref/tag argument" >&2
				exit 1
			fi
			LIBFABRIC_VERSION="$2"
			shift 2
			;;
		-h|--help)
			usage
			exit 0
			;;
		*)
			echo "ERROR: Unknown argument: $1" >&2
			exit 1
			;;
	esac
done

# Resolve relative --prefix against the caller's cwd before cd-ing to WORK_DIR
if [[ "${PREFIX}" != /* ]]; then
	PREFIX="$(pwd)/${PREFIX}"
fi

# Fail fast if Cloud RDMA userspace headers are missing
if [[ ! -f /usr/include/infiniband/verbs.h || ! -f /usr/include/rdma/rdma_cma.h ]]; then
	echo "ERROR: Missing RDMA headers (/usr/include/infiniband/verbs.h or /usr/include/rdma/rdma_cma.h)." >&2
	echo "Ensure you are running on a Cloud RDMA-enabled Google HPC VM image." >&2
	exit 1
fi

# Prefer /run/user/<uid>, falling back to /tmp for startup scripts / non-systemd sessions
TMP_BASE="/run/user/$(id -u)"
if [[ ! -d "${TMP_BASE}" || ! -w "${TMP_BASE}" ]]; then
	TMP_BASE="/tmp"
fi
WORK_DIR=$(mktemp -d -p "${TMP_BASE}" -t gprov-install-XXXXXXXXXX)
cleanup() {
	echo "Cleaning up temporary directory ${WORK_DIR}..."
	rm -rf "${WORK_DIR}"
}
trap cleanup EXIT SIGINT SIGTERM SIGHUP
cd "${WORK_DIR}"
echo "Working in temporary directory ${WORK_DIR}"

echo "Checking build dependencies..."
DEPS=(git libuuid-devel make gcc autoconf automake libtool)
if ${INSTALL_RV}; then
	DEPS+=(kernel-rpm-macros rpm-build "kernel-devel-$(uname -r)")
fi
MISSING_DEPS=()
for pkg in "${DEPS[@]}"; do
	if ! rpm -q "${pkg}" >/dev/null 2>&1; then
		MISSING_DEPS+=("${pkg}")
	fi
done
if [[ ${#MISSING_DEPS[@]} -gt 0 ]]; then
	echo "Installing missing build dependencies: ${MISSING_DEPS[*]}"
	sudo dnf install -y --setopt=skip_if_unavailable=True "${MISSING_DEPS[@]}"
else
	echo "All build dependencies are already installed."
fi

if ${INSTALL_RV}; then
	echo "Building and installing iefs-kernel-updates (RV kernel module)..."
	git clone https://github.com/intel/iefs-kernel-updates.git
	pushd iefs-kernel-updates/
	git checkout "${IEFS_KERNEL_UPDATES_VERSION}"
	for commit in "${IEFS_CHERRY_PICK_COMMITS[@]}"; do
		git -c user.name="rv-build" -c user.email="rv-build@localhost" cherry-pick "${commit}"
	done
	if [[ ${#IEFS_OOT_PATCHES[@]} -gt 0 ]]; then
		for patch in "${IEFS_OOT_PATCHES[@]}"; do
			echo "Downloading and applying OOT RV patch ${patch}..."
			curl -fsSL --retry 3 --retry-delay 2 "${IEFS_PATCH_BASE_URL}/${patch}" -o "${WORK_DIR}/${patch}"
			git -c user.name="rv-build" -c user.email="rv-build@localhost" am "${WORK_DIR}/${patch}"
		done
	fi
	./do-update-makerpm.sh -S "${PWD}" -w "${PWD}/tmp"
	# Use a fixed buildroot path without %{VERSION} so EL9 brp-strip skips /usr/lib/debug cleanly.
	rpmbuild --rebuild \
		--define "_topdir $(pwd)" \
		--define "buildroot $(pwd)/BUILDROOT/iefs-kernel-updates" \
		--nodeps tmp/rpmbuild/SRPMS/*.src.rpm
	KVER_MANGLED=$(uname -r | tr '-' '_')
	sudo dnf install -y --disablerepo="*" \
		RPMS/x86_64/kmod-iefs-kernel-updates-"${KVER_MANGLED}"-*.x86_64.rpm \
		RPMS/x86_64/iefs-kernel-updates-devel-"${KVER_MANGLED}"-*.x86_64.rpm
	popd
fi

if [[ ! -f /usr/include/rdma/rv_user_ioctls.h ]]; then
	echo "ERROR: Missing /usr/include/rdma/rv_user_ioctls.h (from iefs-kernel-updates-devel)." >&2
	echo "Install the RV development headers first, or re-run without --no-rv." >&2
	exit 1
fi

echo "Building and installing libfabric-gcp (${LIBFABRIC_VERSION}) into ${PREFIX}..."
git clone --depth 1 --branch "${LIBFABRIC_VERSION}" "${LIBFABRIC_REPO}" libfabric-gcp
pushd libfabric-gcp
./autogen.sh
./configure --prefix="${PREFIX}" \
	--enable-rxm=yes \
	--enable-rxd=yes \
	--enable-lnx=yes \
	--enable-shm=yes \
	--enable-udp=yes \
	--enable-tcp=yes \
	--enable-verbs=yes \
	--enable-psm3=yes \
	--with-psm3-rv=yes \
	--enable-gprov=yes \
	--disable-efa \
	--disable-mrail \
	--disable-xpmem \
	--disable-opx \
	--disable-usnic
make -j"$(nproc)"
INSTALL_CMD=()
CHECK_DIR="${PREFIX}"
while [[ ! -e "${CHECK_DIR}" && "${CHECK_DIR}" != "/" ]]; do
	CHECK_DIR=$(dirname "${CHECK_DIR}")
done
if [[ ! -w "${CHECK_DIR}" ]]; then
	INSTALL_CMD=(sudo)
fi
"${INSTALL_CMD[@]}" make install
if [[ -f COPYING ]]; then
	"${INSTALL_CMD[@]}" install -Dm644 COPYING "${PREFIX}/share/licenses/libfabric/COPYING"
fi
popd

if ${INSTALL_RV}; then
	if [[ -d /sys/module/rv ]]; then
		echo "Unloading existing rv module..."
		if ! sudo modprobe -r rv; then
			echo "WARNING: Failed to unload existing 'rv' module because it is currently in use." >&2
			echo "The updated rv package has been installed on disk, but the old module is still loaded in memory." >&2
			echo "Stop any processes using 'rv' and run 'sudo modprobe -r rv && sudo modprobe rv' (or reboot) to load the new module." >&2
		fi
	fi
	sudo modprobe rdma_cm rdma_ucm || true
	sudo modprobe rv
fi

echo "Installation complete!"
echo "Verify with:"
echo "  test -e /dev/rv && echo 'RV module loaded'"
echo "  LD_LIBRARY_PATH=${PREFIX}/lib:\${LD_LIBRARY_PATH:-} ${PREFIX}/bin/fi_info -p gprov"
