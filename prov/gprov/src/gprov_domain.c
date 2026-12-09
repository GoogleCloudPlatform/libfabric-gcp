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

#include "gprov.h"
#include <ofi_enosys.h>

GPROV_DEFINE_FID_OPS(domain, gprov_domain, domain, backend_domain)

static int gprov_domain_av_open(struct fid_domain *domain,
				struct fi_av_attr *attr, struct fid_av **av,
				void *context)
{
	struct gprov_domain *gprov_dom =
		container_of(domain, struct gprov_domain, domain);
	return fi_av_open(gprov_dom->backend_domain, attr, av, context);
}

static int gprov_domain_cq_open(struct fid_domain *domain,
				struct fi_cq_attr *attr, struct fid_cq **cq,
				void *context)
{
	struct gprov_domain *gprov_dom =
		container_of(domain, struct gprov_domain, domain);
	return fi_cq_open(gprov_dom->backend_domain, attr, cq, context);
}

static int gprov_domain_cntr_open(struct fid_domain *domain,
				  struct fi_cntr_attr *attr,
				  struct fid_cntr **cntr, void *context)
{
	struct gprov_domain *gprov_dom =
		container_of(domain, struct gprov_domain, domain);
	return fi_cntr_open(gprov_dom->backend_domain, attr, cntr, context);
}

static int gprov_domain_endpoint2(struct fid_domain *domain,
				  struct fi_info *info, struct fid_ep **ep,
				  uint64_t flags, void *context)
{
	return gprov_ep_open(domain, info, ep, context);
}

static struct fi_ops_domain gprov_domain_ops = {
	.size = sizeof(struct fi_ops_domain),
	.av_open = gprov_domain_av_open,
	.cq_open = gprov_domain_cq_open,
	.endpoint = gprov_ep_open,
	.scalable_ep = fi_no_scalable_ep,
	.cntr_open = gprov_domain_cntr_open,
	.poll_open = fi_no_poll_open,
	.stx_ctx = fi_no_stx_context,
	.srx_ctx = fi_no_srx_context,
	.query_atomic = fi_no_query_atomic,
	.query_collective = fi_no_query_collective,
	.endpoint2 = gprov_domain_endpoint2,
};

GPROV_DEFINE_FID_OPS(mr, gprov_mr, mr, backend_mr)

static int gprov_mr_regattr(struct fid *fid, const struct fi_mr_attr *attr,
			    uint64_t flags, struct fid_mr **mr)
{
	struct gprov_domain *gprov_dom =
		container_of(fid, struct gprov_domain, domain.fid);
	struct gprov_mr *gprov_mr;
	int ret;

	gprov_mr = calloc(1, sizeof(*gprov_mr));
	if (!gprov_mr)
		return -FI_ENOMEM;

	gprov_mr->domain = gprov_dom;
	gprov_mr->mr.fid.fclass = FI_CLASS_MR;
	gprov_mr->mr.fid.context = attr ? attr->context : NULL;
	gprov_mr->mr.fid.ops = &gprov_mr_fi_ops;

	ret = fi_mr_regattr(gprov_dom->backend_domain, attr, flags,
			    &gprov_mr->backend_mr);
	if (ret) {
		free(gprov_mr);
		return ret;
	}

	gprov_mr->mr.mem_desc = gprov_mr->backend_mr->mem_desc;
	gprov_mr->mr.key = gprov_mr->backend_mr->key;
	*mr = &gprov_mr->mr;
	return FI_SUCCESS;
}

static int gprov_mr_regv(struct fid *fid, const struct iovec *iov, size_t count,
			 uint64_t access, uint64_t offset,
			 uint64_t requested_key, uint64_t flags,
			 struct fid_mr **mr, void *context)
{
	struct fi_mr_attr attr;

	memset(&attr, 0, sizeof(attr));
	attr.mr_iov = iov;
	attr.iov_count = count;
	attr.access = access;
	attr.offset = offset;
	attr.requested_key = requested_key;
	attr.context = context;

	return gprov_mr_regattr(fid, &attr, flags, mr);
}

static int gprov_mr_reg(struct fid *fid, const void *buf, size_t len,
			uint64_t access, uint64_t offset,
			uint64_t requested_key, uint64_t flags,
			struct fid_mr **mr, void *context)
{
	struct iovec iov;

	iov.iov_base = (void *) buf;
	iov.iov_len = len;

	return gprov_mr_regv(fid, &iov, 1, access, offset, requested_key, flags,
			     mr, context);
}

static struct fi_ops_mr gprov_mr_ops = {
	.size = sizeof(struct fi_ops_mr),
	.reg = gprov_mr_reg,
	.regv = gprov_mr_regv,
	.regattr = gprov_mr_regattr,
};

int gprov_domain_open(struct fid_fabric *fabric, struct fi_info *info,
		      struct fid_domain **dom, void *context)
{
	struct gprov_fabric *gprov_fab =
		container_of(fabric, struct gprov_fabric, fabric);
	struct gprov_domain *gprov_dom;
	struct fi_info *backend_info = NULL;
	int ret;

	gprov_dom = calloc(1, sizeof(*gprov_dom));
	if (!gprov_dom)
		return -FI_ENOMEM;

	gprov_dom->fabric = gprov_fab;
	gprov_dom->domain.fid.fclass = FI_CLASS_DOMAIN;
	gprov_dom->domain.fid.context = context;
	gprov_dom->domain.fid.ops = &gprov_domain_fi_ops;
	gprov_dom->domain.ops = &gprov_domain_ops;
	gprov_dom->domain.mr = &gprov_mr_ops;

	if (info) {
		backend_info = fi_dupinfo(info);
		if (backend_info && backend_info->fabric_attr) {
			free(backend_info->fabric_attr->prov_name);
			backend_info->fabric_attr->prov_name =
				strdup(gprov_active_backend);
		}
	}

	ret = fi_domain(gprov_fab->backend_fabric,
			backend_info ? backend_info : info,
			&gprov_dom->backend_domain, context);
	if (backend_info)
		fi_freeinfo(backend_info);

	if (ret) {
		free(gprov_dom);
		return ret;
	}

	*dom = &gprov_dom->domain;
	return FI_SUCCESS;
}
