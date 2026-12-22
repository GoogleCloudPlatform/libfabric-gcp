# libfabric-gcp

`libfabric-gcp` is Google Cloud's distribution of
[Open Fabrics Interfaces (libfabric)](https://github.com/ofiwg/libfabric)
including the `gprov` meta-provider for Google Cloud RDMA workloads.

This repository is dual-licensed under the BSD 2-Clause License or GNU General
Public License (GPL) Version 2 (see [COPYING](COPYING)), matching upstream
`ofiwg/libfabric`. See [CONTRIBUTING.md](CONTRIBUTING.md) for contribution
guidelines.

## Quick Install & Usage (Google Cloud H4D)

On Google Cloud H4D instances (Rocky Linux 8 / Rocky Linux 9) with Cloud RDMA, install the Intel Rendezvous (RV) kernel module (`/dev/rv`) and `libfabric-gcp` into `/opt/libfabric` on every compute node:

```bash
curl -fsSL https://raw.githubusercontent.com/GoogleCloudPlatform/libfabric-gcp/release/v2.6-gcp/contrib/gcp/install_gprov.sh | bash
```

Pass `--no-rv` if `/dev/rv` and `iefs-kernel-updates-devel` are already installed on the node, or `--prefix <dir>` to install into a custom directory (non-root installs work without `sudo` when `--no-rv`, a user-writable `--prefix`, and pre-installed build tools are used; e.g. `curl -fsSL ... | bash -s -- --no-rv --prefix "$HOME/libfabric"`).

### Verify the installation

```bash
test -e /dev/rv && echo "RV module loaded"
LD_LIBRARY_PATH="/opt/libfabric/lib:${LD_LIBRARY_PATH:-}" /opt/libfabric/bin/fi_info -p gprov
```

### Run Intel MPI with `gprov`

Point Intel MPI (2021.17.2 or later) to `/opt/libfabric`. Intel MPI uses `gprov` as the default provider automatically (optionally set `I_MPI_OFI_PROVIDER="gprov"` to specify it explicitly):

```bash
export LD_LIBRARY_PATH="/opt/libfabric/lib:${LD_LIBRARY_PATH:-}"
export I_MPI_OFI_LIBRARY="/opt/libfabric/lib/libfabric.so"
export I_MPI_OFI_LIBRARY_INTERNAL=0
export I_MPI_FABRICS="shm:ofi"

mpirun -n TOTAL_PROCESSES -ppn PROCESSES_PER_NODE \
  -hostfile HOST_FILE ./YOUR_APPLICATION
```

If migrating from an existing RxM or PSM3 script, clear any legacy `FI_PROVIDER`, `FI_PROVIDER_PATH`, `FI_UNIVERSE_SIZE`, `PSM3_*`, `FI_OFI_RXM_*`, `FI_VERBS_*`, `FI_PSM3_*`, or `IRDMA_*` exports first so they do not override `gprov`.

## Privacy & Telemetry

`libfabric-gcp` (including the `gprov` meta-provider) is an unprivileged
userspace networking library running strictly inside customer guest VMs. It
does **not** collect, store, or transmit any user, customer, or telemetry data
to Google.

## Disabling or Uninstalling `gprov`

- **Disable at runtime:** Select a native Libfabric provider directly via
  `FI_PROVIDER="verbs;ofi_rxm"` or `FI_PROVIDER=psm3`, or exclude `gprov` with
  `FI_PROVIDER="^gprov"`.
- **Disable at build time:** Pass `--enable-gprov=no` to `./configure`.
- **Uninstall:** Run `make uninstall` (for source builds) or remove the package
  via your package manager (e.g., `spack uninstall libfabric`).

## Security

To report a security vulnerability, please see [SECURITY.md](SECURITY.md) or
submit a report at [g.co/vulnz](https://g.co/vulnz).

Eligibility for the [Google Open Source Software Vulnerability Rewards Program](https://bughunters.google.com/open-source-security)
is determined by the [Google Open Source Software Vulnerability Reward Program Rules](https://bughunters.google.com/about/rules/open-source/google-open-source-software-vulnerability-reward-program-rules).

---

# libfabric

libfabric, also known as Open Fabrics Interfaces (OFI), is a framework focused
on exporting high-performance networking services to applications.  It
specifically targets parallel and distributed applications and middleware.

See [the OFI website](http://libfabric.org) for more details, including a
description and overview of the project, and detailed documentation of the
libfabric APIs.

You can join the libfabric mailing lists from www.openfabrics.org (membership
in the Open Fabrics Alliance is NOT required to join the mailing lists).
libfabric discussions are also available on slack: libfabric.slack.com.

## Installing pre-built libfabric packages

On OS X, the latest release of libfabric can be installed using the
[Homebrew](https://github.com/Homebrew/homebrew) package manager using the
following command:

```bash
$ brew install libfabric
```

Libfabric pre-built binaries may be available from other sources, such as Linux
distributions.

## Building and installing libfabric from source

Distribution tarballs are available from the Github
[releases](https://github.com/ofiwg/libfabric/releases) tab.

If you are building libfabric from a developer git clone, you must first run
the `autogen.sh` script. This will invoke the GNU Autotools to bootstrap
libfabric's configuration and build mechanisms. If you are building libfabric
from an official distribution tarball, there is no need to run `autogen.sh`;
libfabric distribution tarballs are already bootstrapped for you.

Libfabric currently supports GNU/Linux, Free BSD, and OS X.

### Configure options

The `configure` script has many built-in options (see `./configure --help`).
Some useful options are:

```
--prefix=<directory>
```

By default `make install` will place the files in the `/usr` tree.
The `--prefix` option specifies that libfabric files should be installed into
the tree specified by named `<directory>`. The executables will be located at
`<directory>/bin`.

```
--with-valgrind=<directory>
```

Directory where valgrind is installed. If valgrind is found, then valgrind
annotations are enabled. This may incur a performance penalty.

```
--enable-debug
```

Enable debug code paths. This enables various extra checks and allows for using
the highest verbosity logging output that is normally compiled out in
production builds.

```
--enable-<provider>=[yes|no|auto|dl|<directory>]
--disable-<provider>
```

This enables or disables the provider named `<provider>`. Valid options are:
- auto (This is the default if the `--enable-<provider>` option isn't specified)

  The provider will be enabled if all of its requirements are satisfied. If one
  of the requirements cannot be satisfied, then the provider is disabled.
- yes (This is the default if the `--enable-<provider>` option is specified)

  The configure script will abort if the provider cannot be enabled (e.g., due
  to some of its requirements not being available.
- no

  Disable the provider. This is synonymous with `--disable-<provider>`.
- dl

  Enable the provider and build it as a loadable library.
- \<directory\>

  Enable the provider and use the installation given in `<directory>`.

### Examples

Consider the following example:

```bash
$ ./configure --prefix=/opt/libfabric --disable-sockets && make -j 32 && sudo make install
```
This will tell libfabric to disable the `sockets` provider, and install
libfabric in the `/opt/libfabric` tree. All other providers will be enabled if
possible and all debug features will be disabled.

Alternatively:

```bash
$ ./configure --prefix=/opt/libfabric --enable-debug --enable-psm3=dl && make -j 32 && sudo make install
```

This will tell libfabric to enable the `psm3` provider as a loadable library,
enable all debug code paths, and install libfabric to the `/opt/libfabric`
tree. All other providers will be enabled if possible.


## Validate installation

The fi_info utility can be used to validate the libfabric and provider
installation and provide details about provider support and available
interfaces.  See `fi_info(1)` man page for details on using the fi_info
utility.  fi_info is installed as part of the libfabric package.

A more comprehensive test package is available via the fabtests package.


## Providers

### gprov

***

The `gprov` provider is Google Cloud's meta-provider for Google Cloud RDMA
workloads. It exposes a unified Libfabric interface (`verbs;ofi_rxm;gprov` and
`psm3;gprov`) and delegates to either `verbs;ofi_rxm` or `psm3` based on job
scale or explicit configuration:

- `verbs;ofi_rxm` (mode `0`): selected at small-to-medium scale, when the
  estimated per-node connection ceiling is below `FI_GPROV_MAX_QP` (default
  `800000`).
- `psm3` (mode `1`): selected at larger scale, when the estimated connection
  ceiling meets or exceeds `FI_GPROV_MAX_QP`, to avoid queue-pair exhaustion
  (also automatically selected for detected `star-ccm+`/`starccm+` binaries).

By default, `gprov` reads the cluster-global rank count from supported MPI and
job launchers (Open MPI/PRRTE, Intel MPI/Hydra, or Slurm via
`SLURM_STEP_NUM_TASKS`, defaulting to `verbs;ofi_rxm` for standalone processes)
to select a single backend without cross-backend fallback. You can override the
backend explicitly with `FI_GPROV_MODE` (`0` for `verbs;ofi_rxm`, `1` for
`psm3`) or via provider filters such as `FI_PROVIDER`.

When active, `gprov` applies baseline Google Cloud RDMA (`irdma`) platform
defaults and exposes unified `FI_GPROV_*` tuning variables (rendezvous
threshold, inline size, TX/RX queue depths, CQ size, MR cache size, and
interface selection) while preserving explicit backend-specific overrides and
enforcing hardware and coupled parameter limits. Run `fi_info -g gprov` to list
the available `FI_GPROV_*` parameters. See
[Disabling or Uninstalling `gprov`](#disabling-or-uninstalling-gprov) above to
disable it at runtime or build time.

#### Dependencies

- Requires `verbs` and `ofi_rxm`, and/or `psm3` (with optional `rv` kernel
  module support for `psm3`), depending on the backend(s) used.

### opx

***

The OPX provider is an updated Libfabric provider for Omni-Path HPC
fabrics. The other provider for Omni-Path is PSM2.

The OPX provider began as a fork of the libfabric BGQ provider, with the
hardware-specific parts re-written for the Omni-Path hfi1 fabric
interface card. Therefore OPX inherits several desirable characteristics
of the BGQ driver, and analysis of instruction counts and cache line
footprints of most HPC operations show OPX being lighter weight than
PSM2 on the host software stack, leading to better overall performance.

See the `fi_opx(7)` man page for more details. See [Cornelis Customer
Center](https://customercenter.cornelisnetworks.com/) for support information.

### psm2

***

The `psm2` provider runs over the PSM 2.x interface that is supported
by the Intel Omni-Path Fabric. PSM 2.x has all the PSM 1.x features plus a set
of new functions with enhanced capabilities. Since PSM 1.x and PSM 2.x are not
ABI compatible, the `psm2` provider only works with PSM 2.x and doesn't support
Intel TrueScale Fabric.

See the `fi_psm2(7)` man page for more details.

### psm3

***

The `psm3` provider provides optimized performance and scalability for most
verbs UD and sockets devices. Additional features and optimizations can be
enabled when running over Intel's E810 Ethernet NICs and/or using Intel's
rendezvous kernel module ([`rv`](https://github.com/intel/iefs-kernel-updates)).
PSM 3.x fully integrates the OFI provider and the underlying PSM3
protocols/implementation and only exports the OFI APIs.

See [`fi_psm3`(7)](https://ofiwg.github.io/libfabric/main/man/fi_psm3.7.html) for more details.

### rxm

***

The `ofi_rxm` provider is an utility provider that supports RDM endpoints emulated
over MSG endpoints of a core provider.

See [`fi_rxm`(7)](https://ofiwg.github.io/libfabric/main/man/fi_rxm.7.html) for more information.

### sockets

***

The sockets provider has been deprecated in favor of the tcp, udp, and
utility providers, which provide improved performance and stability.

The `sockets` provider is a general-purpose provider that can be used on any
system that supports TCP sockets.  The provider is not intended to provide
performance improvements over regular TCP sockets, but rather to allow
developers to write, test, and debug application code even on platforms
that do not have high-performance fabric hardware.  The sockets provider
supports all libfabric provider requirements and interfaces.

See the `fi_sockets(7)` man page for more details.

### tcp

***

The tcp provider is an optimized socket based provider that supports
reliable connected endpoints.  The current version is the redesigned
one previously called the net provider.  This version supports both
MSG endpoints and RDM endpoints. It can also work in conjunction with
the rxm provider for apps that need similar RDM behavior as the old
tcp provider.  The tcp provider targets replacing the sockets provider
for applications using standard networking hardware.

See the `fi_tcp(7)` man page for more details.

### udp

***

The `udp` provider is a basic provider that can be used on any system that
supports UDP sockets.  The provider is not intended to provide performance
improvements over regular UDP sockets, but rather allow applications and
provider developers to write, test, and debug their code.  The `udp` provider
forms the foundation of a utility provider that enables the implementation of
libfabric features over any hardware.

See the `fi_udp(7)` man page for more details.

### usnic

***

The `usnic` provider is designed to run over the Cisco VIC (virtualized NIC)
hardware on Cisco UCS servers. It utilizes the Cisco usnic (userspace NIC)
capabilities of the VIC to enable ultra low latency and other offload
capabilities on Ethernet networks.

See the `fi_usnic(7)` man page for more details.

#### Dependencies

- The `usnic` provider depends on library files from either `libnl` version 1
  (sometimes known as `libnl` or `libnl1`) or version 3 (sometimes known as
  `libnl3`). If you are compiling libfabric from source and want to enable
  usNIC support, you will also need the matching `libnl` header files (e.g.,
  if you are building with `libnl` version 3, you need both the header and
  library files from version 3).

#### Configure options

```
--with-libnl=<directory>
```

If specified, look for libnl support. If it is not found, the `usnic`
provider will not be built. If `<directory>` is specified, then check in the
directory and check for `libnl` version 3. If version 3 is not found, then
check for version 1. If no `<directory>` argument is specified, then this
option is redundant with `--with-usnic`.

### verbs

***

The verbs provider enables applications using OFI to be run over any verbs
hardware (Infiniband, iWarp, and RoCE). It uses the Linux Verbs API for network
transport and translates OFI calls to appropriate verbs API calls.
It uses librdmacm for communication management and libibverbs for other control
and data transfer operations.

The verbs provider can also be built on Windows using the Microsoft Network
Direct SPI for network transport.

See the `fi_verbs(7)` man page for more details.

#### Dependencies

- The verbs provider requires libibverbs (v1.1.8 or newer) and librdmacm (v1.0.16
  or newer). If you are compiling libfabric from source and want to enable verbs
  support, you will also need the matching header files for the above two libraries.
  If the libraries and header files are not in default paths, specify them in CFLAGS,
  LDFLAGS and LD_LIBRARY_PATH environment variables.

- Windows built requires Network Direct SPI. If you are compiling libfabric from
  source, you will also need the matching header files for the Network Direct SPI.
  If the libraries and header files are not in default paths, specify them in the
  configuration properties of the VS project.

### shm

***

The shm provider enables applications using OFI to be run over shared memory.

See the `fi_shm(7)` man page for more details.

#### Dependencies

- The shared memory provider only works on Linux platforms and makes use of
  kernel support for 'cross-memory attach' (CMA) data copies for large
  transfers.

### efa

***

The `efa` provider enables the use of libfabric-enabled applications on [Amazon
EC2 Elastic Fabric Adapter (EFA)](https://aws.amazon.com/hpc/efa/), a
custom-built OS bypass hardware interface for inter-instance communication on
EC2.

See [`fi_efa`(7)](https://ofiwg.github.io/libfabric/main/man/fi_efa.7.html) for more information.

## WINDOWS Instructions

It is possible to compile and link libfabric with windows applications.

- 1. You need the NetDirect provider to use RDMA NICs:
  Network Direct SDK/DDK may be obtained as a NuGet package (preferred) from:

  https://www.nuget.org/packages/NetworkDirect

  or downloaded from:

  https://www.microsoft.com/en-us/download/details.aspx?id=36043
  on page press Download button and select NetworkDirect_DDK.zip.

  Extract header files from downloaded
  NetworkDirect_DDK.zip:`\NetDirect\include\` into `include\windows`, or
  add the path to NetDirect headers into VS include paths

- 2. compiling:
  libfabric has 6 Visual Studio solution configurations:

      1-2: Debug/Release ICC (restricted support for Intel Compiler XE 15.0 only)
      3-4: Debug/Release v140 (VS 2015 tool set)
      5-6: Debug/Release v141 (VS 2017 tool set)
      7-8: Debug/Release v142 (VS 2019 tool set)

  Make sure you choose the correct target fitting your compiler.
  By default, the library will be compiled to `<libfabricroot>\x64\<yourconfigchoice>`

- 3. linking your library
  - right-click your project and select properties.
  - choose C/C++ > General and add `<libfabricroot>\include` to "Additional include Directories"
  - choose Linker > Input and add `<libfabricroot>\x64\<yourconfigchoice>\libfabric.lib` to "Additional Dependencies"
  - depending on what you are building you may also need to copy `libfabric.dll` into the target folder of your own project.

### cxi

The CXI provider enables libfabric on Cray's Slingshot network. Slingshot is
comprised of the Rosetta switch and Cassini NIC. Slingshot is an
Ethernet-compliant network. However, The provider takes advantage of proprietary
extensions to support HPC applications.

The CXI provider supports reliable, connection-less endpoint semantics. It
supports two-sided messaging interfaces with message matching offloaded by the
Cassini NIC. It also supports one-sided RMA and AMO interfaces, light-weight
counting events, triggered operations (via the deferred work API), and
fabric-accelerated small reductions.

See the `fi_cxi(7)` man page for more details.

#### Dependencies

- The CXI Provider requires Cassini's optimized HPC protocol which is only
  supported in combination with the Rosetta switch.

- The provider uses the libCXI library for control operations and a set of
  Cassini-specific header files to enable direct hardware access in the data path.
