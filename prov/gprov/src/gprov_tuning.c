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

#include "gprov_tuning.h"
#include "gprov.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#define GPROV_PROC_ENVIRON_PATH	  "/proc/self/environ"
#define GPROV_PROC_ENVIRON_CHUNK  4096
#define GPROV_PROC_ENVIRON_MAX_SZ (4U * 1024U * 1024U)

/*
 * PSM3's Verbs HAL calculates default receive CQ depth as:
 *   hfi_num_recv_cqes = hfi_num_recv_wqes + HFI_TF_NFLOWS (32) + 1000
 * (see prov/psm3/psm3/hal_verbs/verbs_ep.c). When PSM3_NUM_RECV_CQES is
 * explicitly set, it must include this 1032-entry headroom above
 * PSM3_NUM_RECV_WQES to prevent CQ overflow under concurrent tidflows
 * (32 max concurrent receiver-side RDMA Write with Immediate flows +
 * 1000 fixed safety headroom).
 */
#define PSM3_CQ_OVERHEAD_ENTRIES 1032

/*
 * CloudRDMA irdma user-space provider enforces a maximum CQ capacity of
 * uk_attrs->max_hw_cq_size - 1 = 1048575 - 1 = 1048574 entries in ucreate_cq()
 * (see providers/irdma/uverbs.c and ibv_devinfo max_cqe).
 *
 * In Mode 0 (verbs;ofi_rxm), rxm_ep_msg_cq_open() sizes the shared MSG CQ as:
 *   - Non-SRX (default): (msg_rx_size + msg_tx_size) * ofi_universe_size
 *   - SRX (USE_SRX=1):   msg_rx_size + msg_tx_size * ofi_universe_size
 * and rxm_ep_cq_open() sizes the endpoint CQ (and util_cq circular queue) as:
 *   rx_size * 1024 + tx_size * ofi_universe_size
 * (see prov/rxm/src/rxm_ep.c and prov/rxm/src/rxm_init.c).
 *
 * GPROV_MAX_UNIVERSE_SIZE (3072) caps FI_UNIVERSE_SIZE in Pass 3 so that at
 * default rx_size=2048, tx_size=2048, the endpoint CQ stays at 2^23 (8,388,608)
 * entries instead of rounding up to 2^24 (16,777,216) entries.
 */
#define IRDMA_MAX_CQ_ENTRIES	  1048574
#define GPROV_MAX_UNIVERSE_SIZE	  3072
#define RXM_DEFAULT_MSG_RXTX_SIZE 128
#define RXM_DEFAULT_MSG_SRX_SIZE  4096

/*
 * CloudRDMA irdma Gen 3/Gen 4 (Intel IPU E2000) enforces a hardware
 * maximum inline data size of IG3RDMA_MAX_INLINE_DATA_SIZE = 216 bytes in
 * irdma_ucreate_qp() (uk_attrs->max_hw_inline). Requests > 216 fail silently
 * with EINVAL before SQ quanta validation; clamping both FI_VERBS_INLINE_SIZE
 * and PSM3_SEND_IMMEDIATE_SIZE to 216 prevents silent hardware-ceiling
 * rejections in PSM3 and avoids binary-search probe ioctls in prov/verbs,
 * while letting libirdma's coupled SQ-quanta check report any max_send_wr /
 * max_inline conflict explicitly in logs.
 */
#define IRDMA_MAX_INLINE_DATA	  216

/*
 * Strict string-to-size_t parser for raw environment strings.
 * Note: fi_param_get_size_t() cannot be used here because:
 *   1. Transform callbacks receive raw string values directly.
 *   2. During GPROV_INI, downstream providers (psm3, ofi_rxm, verbs) have not
 *      yet run fi_param_define(), and native PSM3_* variables do not use the
 *      FI_<PROV>_* parameter registry.
 */
static bool gprov_parse_size(const char *str, size_t *out)
{
	char *endptr = NULL;
	unsigned long long val;

	if (!str || *str == '\0')
		return false;

	errno = 0;
	val = strtoull(str, &endptr, 10);
	if (errno != 0 || endptr == str || *endptr != '\0')
		return false;

	*out = (size_t) val;
	return true;
}

/*
 * Boolean environment parser matching Libfabric's fi_parse_bool() semantics.
 */
static bool gprov_parse_bool(const char *str)
{
	if (!str || *str == '\0')
		return false;

	return (strcmp(str, "1") == 0 || strcasecmp(str, "true") == 0 ||
		strcasecmp(str, "yes") == 0 || strcasecmp(str, "on") == 0);
}

/*
 * Generates numeric clamping transform callbacks:
 *   - xform_clamp_u16  ([0, 65535]): Clamps FI_OFI_RXM_BUFFER_SIZE so large
 *     FI_GPROV_RNDV_THRESH values do not cause bounce-buffer OOM.
 */
#define DEFINE_CLAMP_FUNC(suffix, max_val, target_env)                     \
	static int xform_clamp_##suffix(const char *in_val, char *out_buf, \
					size_t out_len)                    \
	{                                                                  \
		size_t val = 0;                                            \
		if (!gprov_parse_size(in_val, &val))                       \
			return -FI_EINVAL;                                 \
		if (val > (max_val)) {                                     \
			GPROV_WARN("Clamped %s from %zu to %d (max=%d)",   \
				   target_env, val, (max_val), (max_val)); \
			val = (max_val);                                   \
		}                                                          \
		snprintf(out_buf, out_len, "%zu", val);                    \
		return 0;                                                  \
	}

DEFINE_CLAMP_FUNC(u16, 65535, "FI_OFI_RXM_BUFFER_SIZE")

/*
 * Clamps an inline-size target variable to IRDMA_MAX_INLINE_DATA (216 bytes)
 * and logs a warning whenever FI_GPROV_INLINE_SIZE exceeds the hardware
 * ceiling.
 */
static int gprov_clamp_irdma_inline(const char *target_env, const char *in_val,
				    char *out_buf, size_t out_len)
{
	size_t val = 0;

	if (!gprov_parse_size(in_val, &val))
		return -FI_EINVAL;

	if (val > IRDMA_MAX_INLINE_DATA) {
		GPROV_WARN("Clamped %s from %zu to %d "
			   "(irdma max_hw_inline=%d)",
			   target_env, val, IRDMA_MAX_INLINE_DATA,
			   IRDMA_MAX_INLINE_DATA);
		val = IRDMA_MAX_INLINE_DATA;
	}
	snprintf(out_buf, out_len, "%zu", val);
	return 0;
}

static int xform_clamp_verbs_inline(const char *in_val, char *out_buf,
				    size_t out_len)
{
	return gprov_clamp_irdma_inline("FI_VERBS_INLINE_SIZE", in_val, out_buf,
					out_len);
}

static int xform_clamp_psm3_inline(const char *in_val, char *out_buf,
				   size_t out_len)
{
	return gprov_clamp_irdma_inline("PSM3_SEND_IMMEDIATE_SIZE", in_val,
					out_buf, out_len);
}

/*
 * Checks if `in_val` corresponds to an RDMA Verbs device name (either via
 * `/sys/class/infiniband/<in_val>` or the `irdma` / `mlx` / `hfi` / `roce`
 * device naming convention).
 */
static bool gprov_is_rdma_device_name(const char *in_val)
{
	char sysfs_path[256];

	if (!in_val || *in_val == '\0')
		return false;

	if (strstr(in_val, "/") != NULL)
		return false;

	snprintf(sysfs_path, sizeof(sysfs_path), "/sys/class/infiniband/%s",
		 in_val);
	if (access(sysfs_path, F_OK) == 0)
		return true;

	if (!strncasecmp(in_val, "irdma", 5) ||
	    !strncasecmp(in_val, "mlx", 3) || !strncasecmp(in_val, "hfi", 3) ||
	    !strncasecmp(in_val, "roce", 4))
		return true;

	return false;
}

/*
 * Shared helper for xform_verbs_dev and xform_verbs_net: copies `in_val` into
 * `out_buf` when its classification (RDMA device vs. netdev interface) matches
 * `match_rdma_dev`, or returns -FI_ENODATA so setenv() is skipped for the
 * non-matching target variable.
 */
static int xform_verbs_iface_filter(const char *in_val, bool match_rdma_dev,
				    char *out_buf, size_t out_len)
{
	if (!in_val || *in_val == '\0')
		return -FI_ENODATA;

	if (gprov_is_rdma_device_name(in_val) != match_rdma_dev)
		return -FI_ENODATA;

	snprintf(out_buf, out_len, "%s", in_val);
	return 0;
}

/*
 * Populates FI_VERBS_DEVICE_NAME only when FI_GPROV_IFACE (`in_val`) is an
 * RDMA verbs device name (e.g., `irdma0`, `mlx5_0`).
 */
static int xform_verbs_dev(const char *in_val, char *out_buf, size_t out_len)
{
	return xform_verbs_iface_filter(in_val, true, out_buf, out_len);
}

/*
 * Populates FI_VERBS_IFACE only when FI_GPROV_IFACE (`in_val`) is a network
 * interface name (e.g., `eth0`, `ens4`).
 */
static int xform_verbs_net(const char *in_val, char *out_buf, size_t out_len)
{
	return xform_verbs_iface_filter(in_val, false, out_buf, out_len);
}

/*
 * Table 1: Unified Tunables (FI_GPROV_*) + Unified Tunable Defaults
 */
const struct gprov_unified_entry gprov_unified_table[] = {
	{.gprov_env = "FI_GPROV_RNDV_THRESH",
	 .param_name = "rndv_thresh",
	 .description = "Unified Rendezvous threshold in bytes across "
			"verbs;ofi_rxm and psm3",
	 .rxm_targets = {{"FI_OFI_RXM_BUFFER_SIZE", "4096", xform_clamp_u16},
			 {NULL, NULL, NULL}},
	 .psm3_targets = {{"PSM3_MQ_RNDV_NIC_THRESH", "65536", NULL},
			  {NULL, NULL, NULL}}},
	{.gprov_env = "FI_GPROV_INLINE_SIZE",
	 .param_name = "inline_size",
	 .description = "Unified max hardware inline payload size in bytes",
	 .rxm_targets = {{"FI_VERBS_INLINE_SIZE", "39",
			  xform_clamp_verbs_inline},
			 {NULL, NULL, NULL}},
	 .psm3_targets = {{"PSM3_SEND_IMMEDIATE_SIZE", "64",
			   xform_clamp_psm3_inline},
			  {NULL, NULL, NULL}}},
	{.gprov_env = "FI_GPROV_RX_QUEUE_SIZE",
	 .param_name = "rx_queue_size",
	 .description = "Unified receive work queue depth in descriptors",
	 .rxm_targets = {{"FI_OFI_RXM_RX_SIZE", "2048", NULL},
			 {"FI_VERBS_RX_SIZE", "2048", NULL},
			 {NULL, NULL, NULL}},
	 .psm3_targets = {{"PSM3_NUM_RECV_WQES", "32767", NULL},
			  {NULL, NULL, NULL}}},
	{.gprov_env = "FI_GPROV_TX_QUEUE_SIZE",
	 .param_name = "tx_queue_size",
	 .description = "Unified transmit work queue depth in descriptors",
	 .rxm_targets = {{"FI_OFI_RXM_TX_SIZE", "2048", NULL},
			 {"FI_VERBS_TX_SIZE", "2048", NULL},
			 {NULL, NULL, NULL}},
	 .psm3_targets = {{"PSM3_NUM_SEND_WQES", "4080", NULL},
			  {NULL, NULL, NULL}}},
	{.gprov_env = "FI_GPROV_CQ_SIZE",
	 .param_name = "cq_size",
	 .description = "Unified Completion Queue depth in entries",
	 .rxm_targets = {{NULL, NULL, NULL}},
	 .psm3_targets = {{"PSM3_NUM_RECV_CQES", "65536", NULL},
			  {NULL, NULL, NULL}}},
	{.gprov_env = "FI_GPROV_MR_CACHE_SIZE",
	 .param_name = "mr_cache_size",
	 .description = "Unified kernel MR cache size in MB",
	 .rxm_targets = {{NULL, NULL, NULL}},
	 .psm3_targets = {{"PSM3_RV_MR_CACHE_SIZE", "1024", NULL},
			  {NULL, NULL, NULL}}},
	{.gprov_env = "FI_GPROV_IFACE",
	 .param_name = "iface",
	 .description =
		 "Unified RDMA device name or network interface selector",
	 .rxm_targets = {{"FI_VERBS_DEVICE_NAME", NULL, xform_verbs_dev},
			 {"FI_VERBS_IFACE", NULL, xform_verbs_net},
			 {NULL, NULL, NULL}},
	 .psm3_targets = {{"PSM3_NIC", NULL, NULL}, {NULL, NULL, NULL}}},
};

const size_t gprov_unified_table_count = count_of(gprov_unified_table);

/*
 * Table 2: Tier 0 Fixed Platform Baselines (Hardware/Driver settings with no
 * corresponding FI_GPROV_* knob)
 */
const struct gprov_tier0_entry gprov_tier0_table[] = {
	{"PSM3_HAL", "verbs", NULL},
	{"PSM3_RDMA", "1", NULL},
	{"PSM3_ALLOW_ROUTERS", "1", NULL},
	{"PSM3_MR_CACHE_MODE", "1", NULL},
	{"PSM3_MTU", "-1", NULL},
	{"PSM3_ERRCHK_TIMEOUT", "500:2000:2", NULL},
	{"PSM3_FLOW_CREDITS", "256", NULL},
	{"PSM3_IDENTIFY", "1", NULL},
	{"PSM3_MEMORY", "large", NULL},
	{"PSM3_PRINT_STATS", "0", NULL},
	{"PSM3_RV_FR_PAGE_LIST_LEN", "256", NULL},
	{"PSM3_SEND_REAP_THRESH", "1", NULL},
	{"PSM3_CONNECT_CREDITS", "100", NULL},
	{"FI_PSM3_LAZY_CONN", "1", NULL},
	{"IRDMA_SHARED_UD_CREDITS", "64", NULL},
	{"IRDMA_TRANSPARENT_UD_QD_OVERRIDE", "1", NULL},
	{"FI_OFI_RXM_SAR_LIMIT", "2147483648", NULL},
	{"FI_OFI_RXM_USE_RNDV_WRITE", "0", NULL},
	{"FI_UNIVERSE_SIZE", "3072", NULL},
};

const size_t gprov_tier0_table_count = count_of(gprov_tier0_table);

void gprov_define_tuning_params(void)
{
	size_t i;

	for (i = 0; i < gprov_unified_table_count; i++) {
		fi_param_define(&gprov_prov, gprov_unified_table[i].param_name,
				FI_PARAM_STRING,
				gprov_unified_table[i].description);
	}
}

/*
 * Returns true if gprov environment injection should be skipped.
 * Injection only runs when gprov is explicitly targeted via FI_PROVIDER,
 * I_MPI_OFI_PROVIDER, OMPI_MCA_mtl_ofi_provider_include, or FI_GPROV_MODE.
 */
static bool gprov_should_skip_injection(void)
{
	const char *ompi = getenv("OMPI_MCA_mtl_ofi_provider_include");

	if (gprov_is_env_injection_skipped()) {
		GPROV_LOG("Skipping gprov env injection (surviving_mask == 0)");
		return true;
	}

	if (ompi && *ompi != '\0' && gprov_parse_env_filter_mask(ompi) == 0) {
		GPROV_LOG("Skipping gprov env injection because "
			  "OMPI_MCA_mtl_ofi_provider_include=%s excludes gprov",
			  ompi);
		return true;
	}

	return false;
}

/*
 * Checks whether `name=val` (non-empty) was present in the process's initial
 * execve() environment via /proc/self/environ. Used specifically for
 * FI_OFI_RXM_RX_SIZE (which Intel MPI injects in-process at >= 1025 ranks
 * before dlopen("libfabric.so.1")) to distinguish a genuine user Tier 2
 * override from an MPI runtime injection.
 *
 * Conservatively returns true if /proc/self/environ cannot be opened/read,
 * appears empty/wiped, or exceeds GPROV_PROC_ENVIRON_MAX_SZ.
 */
static bool gprov_env_matches_initial(const char *name, const char *val)
{
	int fd;
	int flags = O_RDONLY;
	char *buf = NULL;
	size_t len = 0;
	size_t cap = GPROV_PROC_ENVIRON_CHUNK;
	size_t name_len, val_len;
	const char *p, *end;
	bool matched = false;
	bool loaded = false;

	if (!name || !val || *val == '\0')
		return false;

#ifdef O_CLOEXEC
	flags |= O_CLOEXEC;
#endif
	fd = open(GPROV_PROC_ENVIRON_PATH, flags);
	if (fd < 0) {
		GPROV_WARN("Unable to open %s (errno=%d); assuming %s is "
			   "user-set",
			   GPROV_PROC_ENVIRON_PATH, errno, name);
		return true;
	}

	buf = malloc(cap);
	if (!buf) {
		GPROV_WARN("Unable to allocate %zu-byte buffer for %s; "
			   "assuming %s is user-set",
			   cap, GPROV_PROC_ENVIRON_PATH, name);
		close(fd);
		return true;
	}

	for (;;) {
		ssize_t n;

		if (len == cap) {
			if (cap >= GPROV_PROC_ENVIRON_MAX_SZ) {
				char extra;
				do {
					n = read(fd, &extra, 1);
				} while (n < 0 && errno == EINTR);
				if (n == 0) {
					loaded = true;
				} else if (n > 0) {
					GPROV_WARN("%s exceeds %u-byte limit; "
						   "assuming %s is user-set",
						   GPROV_PROC_ENVIRON_PATH,
						   GPROV_PROC_ENVIRON_MAX_SZ,
						   name);
				} else {
					GPROV_WARN("Failed reading %s "
						   "(errno=%d); assuming %s "
						   "is user-set",
						   GPROV_PROC_ENVIRON_PATH,
						   errno, name);
				}
				break;
			}
			size_t new_cap = cap * 2;
			if (new_cap > GPROV_PROC_ENVIRON_MAX_SZ)
				new_cap = GPROV_PROC_ENVIRON_MAX_SZ;
			char *tmp = realloc(buf, new_cap);
			if (!tmp) {
				GPROV_WARN("Unable to grow %s buffer to %zu "
					   "bytes; assuming %s is user-set",
					   GPROV_PROC_ENVIRON_PATH, new_cap,
					   name);
				break;
			}
			buf = tmp;
			cap = new_cap;
		}

		n = read(fd, buf + len, cap - len);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			GPROV_WARN("Failed reading %s (errno=%d); assuming %s "
				   "is user-set",
				   GPROV_PROC_ENVIRON_PATH, errno, name);
			break;
		}
		if (n == 0) {
			loaded = true;
			break;
		}
		len += (size_t) n;
	}
	close(fd);

	if (!loaded) {
		free(buf);
		return true;
	}

	if (len == 0) {
		GPROV_WARN("%s is empty; assuming %s is user-set",
			   GPROV_PROC_ENVIRON_PATH, name);
		free(buf);
		return true;
	}

	name_len = strlen(name);
	val_len = strlen(val);
	p = buf;
	end = buf + len;

	while (p < end) {
		const char *nul = memchr(p, '\0', (size_t) (end - p));
		size_t entry_len = nul ? (size_t) (nul - p) :
					 (size_t) (end - p);

		if (entry_len > name_len &&
		    strncmp(p, name, name_len) == 0 && p[name_len] == '=') {
			size_t init_vlen = entry_len - (name_len + 1);
			matched = (init_vlen == val_len &&
				   memcmp(p + name_len + 1, val, val_len) == 0);
			break;
		}

		p = nul ? nul + 1 : end;
	}

	free(buf);
	return matched;
}

static void gprov_apply_target_list(const char *gprov_env, const char *u_val,
				    const struct gprov_target_map *targets)
{
	char buf[256];
	char prev_val[256];
	size_t t;

	for (t = 0; t < GPROV_MAX_TARGETS_PER_PROV && targets[t].env_name;
	     t++) {
		const struct gprov_target_map *target = &targets[t];
		const char *existing = getenv(target->env_name);

		if (existing != NULL) {
			if (u_val == NULL)
				continue;

			if (strcmp(target->env_name, "FI_OFI_RXM_RX_SIZE") !=
				    0 ||
			    gprov_env_matches_initial(target->env_name,
						      existing)) {
				GPROV_WARN("Native override %s=%s takes "
					   "precedence over %s=%s",
					   target->env_name, existing,
					   gprov_env, u_val);
				continue;
			}
		}

		if (u_val != NULL) {
			const char *inject_val = u_val;
			if (target->transform) {
				int rc = target->transform(u_val, buf,
							   sizeof(buf));
				if (rc < 0)
					continue;
				inject_val = buf;
			}
			if (existing != NULL) {
				snprintf(prev_val, sizeof(prev_val), "%s",
					 existing);
				setenv(target->env_name, inject_val, 1);
				GPROV_LOG("Tier 1 Unified %s=%s overrides "
					  "runtime-injected %s=%s -> %s",
					  gprov_env, u_val, target->env_name,
					  prev_val, inject_val);
			} else {
				setenv(target->env_name, inject_val, 0);
				GPROV_LOG("Tier 1 Unified %s=%s -> %s=%s",
					  gprov_env, u_val, target->env_name,
					  inject_val);
			}
		} else if (target->default_val != NULL) {
			setenv(target->env_name, target->default_val, 0);
			GPROV_LOG("Unified Default (%s unset) -> %s=%s",
				  gprov_env, target->env_name,
				  target->default_val);
		}
	}
}

static void gprov_validate_coupled_env(bool user_locked_rxm_buf,
				       bool user_locked_rxm_sar,
				       bool user_locked_psm3_cqes)
{
	size_t buf_sz = 0, sar_sz = 0;
	size_t wqes = 0, cqes = 0;
	size_t univ_sz = 0;
	char tmp[64];

	/*
	 * Coupled Clamp 1: FI_OFI_RXM_BUFFER_SIZE <= FI_OFI_RXM_SAR_LIMIT
	 */
	if (gprov_parse_size(getenv("FI_OFI_RXM_BUFFER_SIZE"), &buf_sz) &&
	    gprov_parse_size(getenv("FI_OFI_RXM_SAR_LIMIT"), &sar_sz) &&
	    buf_sz > sar_sz) {
		if (!user_locked_rxm_buf) {
			size_t clamped = sar_sz > 65535 ? 65535 : sar_sz;
			snprintf(tmp, sizeof(tmp), "%zu", clamped);
			setenv("FI_OFI_RXM_BUFFER_SIZE", tmp, 1);
			GPROV_WARN("Clamped FI_OFI_RXM_BUFFER_SIZE from %zu to "
				   "%zu to satisfy FI_OFI_RXM_SAR_LIMIT=%zu",
				   buf_sz, clamped, sar_sz);
		} else if (!user_locked_rxm_sar) {
			snprintf(tmp, sizeof(tmp), "%zu", buf_sz);
			setenv("FI_OFI_RXM_SAR_LIMIT", tmp, 1);
			GPROV_WARN(
				"Raised FI_OFI_RXM_SAR_LIMIT from %zu to %zu "
				"to satisfy user FI_OFI_RXM_BUFFER_SIZE=%zu",
				sar_sz, buf_sz, buf_sz);
		}
	}

	/*
	 * Coupled Clamp 2:
	 * PSM3_NUM_RECV_CQES >= PSM3_NUM_RECV_WQES + PSM3_CQ_OVERHEAD_ENTRIES
	 */
	if (gprov_parse_size(getenv("PSM3_NUM_RECV_WQES"), &wqes) &&
	    gprov_parse_size(getenv("PSM3_NUM_RECV_CQES"), &cqes) && cqes > 0 &&
	    cqes < wqes + PSM3_CQ_OVERHEAD_ENTRIES && !user_locked_psm3_cqes) {
		size_t min_cqes = wqes + PSM3_CQ_OVERHEAD_ENTRIES;
		snprintf(tmp, sizeof(tmp), "%zu", min_cqes);
		setenv("PSM3_NUM_RECV_CQES", tmp, 1);
		GPROV_WARN("Raised PSM3_NUM_RECV_CQES from %zu to %zu "
			   "(PSM3_NUM_RECV_WQES=%zu + %d)",
			   cqes, min_cqes, wqes, PSM3_CQ_OVERHEAD_ENTRIES);
	}

	/* Unconditionally disable ofi_rxm SRX when gprov is active */
	setenv("FI_OFI_RXM_USE_SRX", "0", 1);
	GPROV_LOG("Forced FI_OFI_RXM_USE_SRX=0");

	/*
	 * Coupled Clamp 3:
	 * Clamp FI_UNIVERSE_SIZE so ofi_rxm's shared MSG CQ does not exceed
	 * irdma's hardware max_cqe limit (IRDMA_MAX_CQ_ENTRIES = 1048574) or
	 * the platform universe size ceiling (GPROV_MAX_UNIVERSE_SIZE = 3072).
	 * Protects both Intel MPI auto-injected FI_UNIVERSE_SIZE (set in
	 * MPIDI_OFI_mpi_init_hook before fi_ini) and user-supplied values.
	 */
	if (gprov_parse_size(getenv("FI_UNIVERSE_SIZE"), &univ_sz) &&
	    univ_sz > 0) {
		bool use_srx = gprov_parse_bool(getenv("FI_OFI_RXM_USE_SRX"));
		size_t msg_rx = 0, msg_tx = 0, max_univ;

		if (!gprov_parse_size(getenv("FI_OFI_RXM_MSG_RX_SIZE"),
				      &msg_rx) ||
		    msg_rx == 0) {
			msg_rx = use_srx ? RXM_DEFAULT_MSG_SRX_SIZE :
					   RXM_DEFAULT_MSG_RXTX_SIZE;
		}
		if (!gprov_parse_size(getenv("FI_OFI_RXM_MSG_TX_SIZE"),
				      &msg_tx) ||
		    msg_tx == 0) {
			msg_tx = RXM_DEFAULT_MSG_RXTX_SIZE;
		}

		if (use_srx) {
			max_univ = (msg_rx < IRDMA_MAX_CQ_ENTRIES) ?
					   (IRDMA_MAX_CQ_ENTRIES - msg_rx) /
						   msg_tx :
					   1;
		} else {
			max_univ = IRDMA_MAX_CQ_ENTRIES / (msg_rx + msg_tx);
		}
		if (max_univ > GPROV_MAX_UNIVERSE_SIZE)
			max_univ = GPROV_MAX_UNIVERSE_SIZE;
		if (max_univ == 0)
			max_univ = 1;

		if (univ_sz > max_univ) {
			snprintf(tmp, sizeof(tmp), "%zu", max_univ);
			setenv("FI_UNIVERSE_SIZE", tmp, 1);
			GPROV_WARN(
				"Clamped FI_UNIVERSE_SIZE from %zu to %zu "
				"for ofi_rxm (max_univ=%d, irdma max_cqe=%d, "
				"msg_rx=%zu, msg_tx=%zu, srx=%d)",
				univ_sz, max_univ, GPROV_MAX_UNIVERSE_SIZE,
				IRDMA_MAX_CQ_ENTRIES, msg_rx, msg_tx,
				use_srx ? 1 : 0);
		}
	}
}

int gprov_apply_env_tunings(void)
{
	bool user_locked_rxm_buf;
	bool user_locked_rxm_sar;
	bool user_locked_psm3_cqes;
	size_t i;

	if (gprov_should_skip_injection())
		return FI_SUCCESS;

	/*
	 * Snapshot explicit Tier 2 user locks for coupled invariant checks
	 * before Pass 1 & Pass 2 populate environ.
	 */
	user_locked_rxm_buf = (getenv("FI_OFI_RXM_BUFFER_SIZE") != NULL);
	user_locked_rxm_sar = (getenv("FI_OFI_RXM_SAR_LIMIT") != NULL);
	user_locked_psm3_cqes = (getenv("PSM3_NUM_RECV_CQES") != NULL);

	/*
	 * Pass 1: Unified Tunables (FI_GPROV_*) & Unified Tunable Defaults
	 */
	for (i = 0; i < gprov_unified_table_count; i++) {
		const struct gprov_unified_entry *entry =
			&gprov_unified_table[i];
		const char *u_val = getenv(entry->gprov_env);

		if (u_val && *u_val == '\0')
			u_val = NULL;

		gprov_apply_target_list(entry->gprov_env, u_val,
					entry->rxm_targets);
		gprov_apply_target_list(entry->gprov_env, u_val,
					entry->psm3_targets);
	}

	/*
	 * Pass 2: Tier 0 Fixed Platform Baselines
	 */
	for (i = 0; i < gprov_tier0_table_count; i++) {
		const struct gprov_tier0_entry *t0 = &gprov_tier0_table[i];
		char buf[128];
		const char *val = t0->default_val;

		if (getenv(t0->env_name) != NULL)
			continue;

		if (t0->dynamic_fn) {
			if (t0->dynamic_fn(NULL, buf, sizeof(buf)) == 0)
				val = buf;
		}

		if (val) {
			setenv(t0->env_name, val, 0);
			GPROV_LOG("Tier 0 Platform Baseline -> %s=%s",
				  t0->env_name, val);
		}
	}

	/*
	 * Pass 3: Coupled Invariant Clamps & Core Libfabric Global Refresh
	 */
	gprov_validate_coupled_env(user_locked_rxm_buf, user_locked_rxm_sar,
				   user_locked_psm3_cqes);

	/*
	 * Core Libfabric latches FI_UNIVERSE_SIZE (via ofi_params_init() in
	 * common.c) earlier in fi_ini(), before GPROV_INIT runs. Re-run
	 * ofi_params_init() (declared in include/ofi.h) so core parameters
	 * reflect the values injected above before RXM_INIT and VERBS_INIT run.
	 */
	ofi_params_init();

	return FI_SUCCESS;
}
