# Temporary `iefs-kernel-updates` Out-of-Tree Patches

These patches are applied by `contrib/gcp/install_gprov.sh` on top of
`intel/iefs-kernel-updates` commit `c9be17c` (plus the upstream stability
cherry-picks listed in `IEFS_CHERRY_PICK_COMMITS`) until the fixes are
merged upstream and `IEFS_KERNEL_UPDATES_VERSION` is updated.

| Patch | Upstream Tracking | Purpose |
| :--- | :--- | :--- |
| `0001-do-update-makerpm-exit-nonzero-on-missing-compat.patch` | https://github.com/intel/iefs-kernel-updates/pull/17 | Return exit code 1 (instead of 0) when `compat/<distro>` is missing. |
| `0002-compat-add-RH98-and-RH99-support.patch` | https://github.com/intel/iefs-kernel-updates/pull/18 | Add `RH98`/`RH99` compat headers and `REG_USER_MR_HAS_DMAH` handling for `ib_device_ops.reg_user_mr()` / `ib_mr->dmah` in EL 9.8+ kernels. |

Drop each patch from this directory and `IEFS_OOT_PATCHES` in
`contrib/gcp/install_gprov.sh` once the corresponding commit is merged in
`intel/iefs-kernel-updates` and picked up by `install_gprov.sh`.
