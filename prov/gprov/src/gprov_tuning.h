/*
 * Copyright (c) 2026 Google LLC. All rights reserved.
 *
 * This software is available to you under a choice of one of two
 * licenses.  You may choose to be licensed under the terms of the GNU
 * General Public License (GPL) Version 2, available from the file
 * COPYING in the main directory of this source tree, or the
 * BSD license below:
 *
 *     Redistribution and use in source and binary forms, with or
 *     without modification, are permitted provided that the following
 *     conditions are met:
 *
 *      - Redistributions of source code must retain the above
 *        copyright notice, this list of conditions and the following
 *        disclaimer.
 *
 *      - Redistributions in binary form must reproduce the above
 *        copyright notice, this list of conditions and the following
 *        disclaimer in the documentation and/or other materials
 *        provided with the distribution.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
 * BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
 * ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef GPROV_TUNING_H
#define GPROV_TUNING_H

#include <stdbool.h>
#include <stddef.h>

/*
 * gprov 3-Tier Configuration & Unified Tuning Model:
 *
 *   1. Tier 0 (Platform Baselines):
 *      Automated, verified CloudRDMA hardware and driver defaults (e.g.,
 *      PSM3_HAL, PSM3_RDMA, IRDMA_*, FI_OFI_RXM_USE_RNDV_WRITE,
 *      FI_UNIVERSE_SIZE) injected at startup so out-of-the-box jobs require
 *      zero manual tuning.
 *
 *   2. Tier 1 (RDMA Unified Tunables - FI_GPROV_*):
 *      A common set of portable RDMA controls (rendezvous threshold, inline
 *      limits, RX/TX queue depths, CQ size, MR cache capacity, and NIC/iface
 *      selector) mapped to the underlying providers (verbs;ofi_rxm and psm3),
 *      with verified per-backend defaults applied when FI_GPROV_* is unset.
 *
 *   3. Tier 2 (Provider-Specific Pass-Through):
 *      Any native provider variable (e.g., FI_OFI_RXM_*, FI_VERBS_*,
 *      FI_PSM3_*, PSM3_*) explicitly set by the user in the environment passes
 *      straight through untouched via setenv(..., 0). For FI_OFI_RXM_RX_SIZE
 *      (which Intel MPI injects in-process at >= 1025 ranks before fi_ini()),
 *      /proc/self/environ is checked so an explicit FI_GPROV_RX_QUEUE_SIZE
 *      overrides the runtime-injected value while preserving genuine user
 *      Tier 2 overrides.
 *
 * Precedence Order:
 *   Explicit User Native Variable (Tier 2) > Explicit Unified Variable
 *   (Tier 1: FI_GPROV_*) > Runtime-Injected Defaults > Platform Default
 *   (Tier 0 Baseline / Unified Default)
 */

#define GPROV_MAX_TARGETS_PER_PROV 4

/*
 * Transform callback signature for converting a user-supplied FI_GPROV_*
 * value or computing a dynamic baseline value.
 *
 * Return values:
 *   0           : Success; out_buf contains the null-terminated string to pass
 *                 to setenv(target_env, out_buf, 0).
 *   -FI_ENODATA : Conditional skip; do not call setenv() for this target
 *                 (e.g., when FI_GPROV_IFACE specifies a netdev vs. RDMA dev).
 *   < 0         : Error or invalid value; skip setenv().
 */
typedef int (*gprov_xform_fn)(const char *in_val, char *out_buf,
			      size_t out_len);

/*
 * One target provider variable mapped to a Unified Knob (Table 1).
 * Separates the value injected when FI_GPROV_* is set (via transform or 1:1)
 * from the Unified Tunable Default injected when FI_GPROV_* is unset.
 */
struct gprov_target_map {
	const char *env_name; /* e.g., "FI_OFI_RXM_BUFFER_SIZE" */
	const char *default_val; /* Unified Tunable Default when FI_GPROV_* is
				    unset */
	gprov_xform_fn transform; /* NULL = 1:1 copy when FI_GPROV_* is set */
};

/*
 * Table 1 Entry: Unified Tunables (FI_GPROV_*) + Their Per-Target Defaults.
 */
struct gprov_unified_entry {
	const char *gprov_env; /* e.g., "FI_GPROV_RNDV_THRESH" */
	const char *param_name; /* e.g., "rndv_thresh" for fi_param_define */
	const char *description;
	struct gprov_target_map rxm_targets[GPROV_MAX_TARGETS_PER_PROV];
	struct gprov_target_map psm3_targets[GPROV_MAX_TARGETS_PER_PROV];
};

/*
 * Table 2 Entry: Tier 0 Fixed Platform Baselines (Hardware/Driver settings
 * that have no corresponding FI_GPROV_* knob).
 */
struct gprov_tier0_entry {
	const char *env_name; /* e.g., "PSM3_RDMA" */
	const char *default_val; /* e.g., "1" */
	gprov_xform_fn dynamic_fn; /* Optional dynamic generator (e.g.,
				      FI_UNIVERSE_SIZE) */
};

extern const struct gprov_unified_entry gprov_unified_table[];
extern const size_t gprov_unified_table_count;

extern const struct gprov_tier0_entry gprov_tier0_table[];
extern const size_t gprov_tier0_table_count;

/*
 * Registers FI_GPROV_* parameters with Libfabric core via fi_param_define()
 * so they appear in `fi_info -e`.
 */
void gprov_define_tuning_params(void);

/*
 * Executes the 3-Pass setenv(..., 0) injection engine:
 *   Pass 1: Unified Tunables (FI_GPROV_*) & Unified Tunable Defaults
 *   Pass 2: Tier 0 Fixed Platform Baselines
 *   Pass 3: Coupled cross-parameter invariant clamps + Core global refresh
 */
int gprov_apply_env_tunings(void);

#endif /* GPROV_TUNING_H */
