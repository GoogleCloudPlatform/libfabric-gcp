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

#ifndef GPROV_H
#define GPROV_H

#include <ofi.h>
#include <ofi_prov.h>
#include <ofi_util.h>
#include <rdma/fabric.h>
#include <rdma/fi_atomic.h>
#include <rdma/fi_cm.h>
#include <rdma/fi_domain.h>
#include <rdma/fi_endpoint.h>
#include <rdma/fi_eq.h>
#include <rdma/fi_errno.h>
#include <rdma/fi_ext.h>
#include <rdma/fi_rma.h>
#include <rdma/fi_tagged.h>
#include <rdma/providers/fi_log.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GPROV_LOG(fmt, ...) \
	FI_INFO(&gprov_prov, FI_LOG_CORE, fmt "\n", ##__VA_ARGS__)

#define GPROV_DBG(fmt, ...) \
	FI_DBG(&gprov_prov, FI_LOG_CORE, fmt "\n", ##__VA_ARGS__)

#define GPROV_WARN(fmt, ...) \
	FI_WARN(&gprov_prov, FI_LOG_CORE, fmt "\n", ##__VA_ARGS__)

extern struct fi_provider gprov_prov;
extern char gprov_active_backend[64];

#define GPROV_DEFAULT_MAX_QP	 800000ULL
#define GPROV_DEFAULT_ARCH_CORES 192

#define GPROV_MASK_NONE 0x0U
#define GPROV_MASK_PSM3 (1U << 0)
#define GPROV_MASK_RXM	(1U << 1)
#define GPROV_MASK_ALL	(GPROV_MASK_PSM3 | GPROV_MASK_RXM)

bool gprov_is_env_injection_skipped(void);
uint32_t gprov_parse_env_filter_mask(const char *filter);
uint32_t gprov_parse_hint_mask(const char *hint);

enum gprov_mode {
	GPROV_MODE_AUTO = -1,
	GPROV_MODE_RXM = 0,
	GPROV_MODE_PSM3 = 1,
};

enum gprov_launcher_type {
	GPROV_LAUNCHER_UNKNOWN = 0,
	GPROV_LAUNCHER_OVERRIDE,
	GPROV_LAUNCHER_SLURM,
	GPROV_LAUNCHER_OPENMPI,
	GPROV_LAUNCHER_INTELMPI,
	GPROV_LAUNCHER_STANDALONE,
};

struct gprov_topology {
	uint64_t total_ranks;
	uint32_t ppn_eff;
	uint64_t connection_ceiling;
	uint64_t max_qp;
	enum gprov_launcher_type launcher;
	int auto_selected_mode;
	bool app_override;
	const char *app_name;
};

static inline const char *gprov_path_basename(const char *path)
{
	const char *base, *slash;

	if (!path || *path == '\0')
		return NULL;

	slash = strrchr(path, '/');
	base = slash ? slash + 1 : path;
	return *base != '\0' ? base : NULL;
}

uint32_t gprov_get_arch_cores(void);
uint64_t gprov_get_max_qp_threshold(void);
void gprov_set_process_argv0(const char *argv0);
const char *gprov_match_starccm_binary(const char *path);
const char *gprov_detect_starccm_app(void);
int gprov_evaluate_scale_policy(struct gprov_topology *topo);

/*
 * Object wrapping structures
 */

struct gprov_fabric {
	struct fid_fabric fabric;
	struct fid_fabric *backend_fabric;
};

struct gprov_domain {
	struct fid_domain domain;
	struct fid_domain *backend_domain;
	struct gprov_fabric *fabric;
};

struct gprov_eq {
	struct fid_eq eq;
	struct fid_eq *backend_eq;
	struct gprov_fabric *fabric;
};

struct gprov_mr {
	struct fid_mr mr;
	struct fid_mr *backend_mr;
	struct gprov_domain *domain;
};

struct gprov_pep {
	struct fid_pep pep;
	struct fid_pep *backend_pep;
	struct gprov_fabric *fabric;
};

struct gprov_ep {
	struct fid_ep ep;
	struct fid_ep *backend_ep;
	struct gprov_domain *domain;
};

/* Convert gprov wrapped fid to backend fid */
struct fid *gprov_to_backend_fid(const struct fid *fid);
int gprov_bind(struct fid *fid, struct fid *bfid, uint64_t flags);
int gprov_control(struct fid *fid, int command, void *arg);

/* Macro to define standard fid ops and close handler */
#define GPROV_DEFINE_FID_OPS(name, struct_type, fid_member, backend_member)    \
	static int gprov_##name##_close(struct fid *fid)                       \
	{                                                                      \
		struct struct_type *obj =                                      \
			container_of(fid, struct struct_type, fid_member.fid); \
		int ret = 0;                                                   \
		if (obj->backend_member)                                       \
			ret = fi_close(&obj->backend_member->fid);             \
		free(obj);                                                     \
		return ret;                                                    \
	}                                                                      \
	static struct fi_ops gprov_##name##_fi_ops = {                         \
		.size = sizeof(struct fi_ops),                                 \
		.close = gprov_##name##_close,                                 \
		.bind = gprov_bind,                                            \
		.control = gprov_control,                                      \
		.ops_open = fi_no_ops_open,                                    \
	};

/* Operations */
int gprov_fabric_open(struct fi_fabric_attr *attr, struct fid_fabric **fabric,
		      void *context);
int gprov_domain_open(struct fid_fabric *fabric, struct fi_info *info,
		      struct fid_domain **dom, void *context);
int gprov_ep_open(struct fid_domain *domain, struct fi_info *info,
		  struct fid_ep **ep, void *context);
int gprov_pep_open(struct fid_fabric *fabric, struct fi_info *info,
		   struct fid_pep **pep, void *context);
int gprov_eq_open(struct fid_fabric *fabric, struct fi_eq_attr *attr,
		  struct fid_eq **eq, void *context);

int gprov_resolve_backend(uint32_t version, const char *node,
			  const char *service, uint64_t flags,
			  const struct fi_info *hints, struct fi_info **info);

#endif /* GPROV_H */
