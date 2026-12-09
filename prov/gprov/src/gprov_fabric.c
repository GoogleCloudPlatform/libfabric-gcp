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

struct fid *gprov_to_backend_fid(const struct fid *fid)
{
	if (!fid)
		return NULL;

	switch (fid->fclass) {
	case FI_CLASS_FABRIC:
		return &container_of(fid, struct gprov_fabric, fabric.fid)
				->backend_fabric->fid;
	case FI_CLASS_DOMAIN:
		return &container_of(fid, struct gprov_domain, domain.fid)
				->backend_domain->fid;
	case FI_CLASS_EQ:
		return &container_of(fid, struct gprov_eq, eq.fid)
				->backend_eq->fid;
	case FI_CLASS_MR:
		return &container_of(fid, struct gprov_mr, mr.fid)
				->backend_mr->fid;
	case FI_CLASS_PEP:
		return &container_of(fid, struct gprov_pep, pep.fid)
				->backend_pep->fid;
	case FI_CLASS_EP:
	case FI_CLASS_RX_CTX:
	case FI_CLASS_TX_CTX:
	case FI_CLASS_SRX_CTX:
	case FI_CLASS_STX_CTX:
	case FI_CLASS_SEP:
		return &container_of(fid, struct gprov_ep, ep.fid)
				->backend_ep->fid;
	default:
		return (struct fid *) fid;
	}
}

int gprov_bind(struct fid *fid, struct fid *bfid, uint64_t flags)
{
	struct fid *backend_fid = gprov_to_backend_fid(fid);
	struct fid *backend_bfid = gprov_to_backend_fid(bfid);

	if (!backend_fid || !backend_bfid || !backend_fid->ops ||
	    !backend_fid->ops->bind)
		return -FI_EINVAL;

	return backend_fid->ops->bind(backend_fid, backend_bfid, flags);
}

int gprov_control(struct fid *fid, int command, void *arg)
{
	struct fid *backend_fid = gprov_to_backend_fid(fid);

	if (!backend_fid || !backend_fid->ops || !backend_fid->ops->control)
		return -FI_EINVAL;

	return backend_fid->ops->control(backend_fid, command, arg);
}

GPROV_DEFINE_FID_OPS(fabric, gprov_fabric, fabric, backend_fabric)

static int gprov_fabric_wait_open(struct fid_fabric *fabric,
				  struct fi_wait_attr *attr,
				  struct fid_wait **waitset)
{
	struct gprov_fabric *gprov_fab =
		container_of(fabric, struct gprov_fabric, fabric);
	return gprov_fab->backend_fabric->ops->wait_open(
		gprov_fab->backend_fabric, attr, waitset);
}

static struct fi_ops_fabric gprov_fabric_ops = {
	.size = sizeof(struct fi_ops_fabric),
	.domain = gprov_domain_open,
	.passive_ep = gprov_pep_open,
	.eq_open = gprov_eq_open,
	.wait_open = gprov_fabric_wait_open,
	.trywait = fi_no_trywait,
};

int gprov_fabric_open(struct fi_fabric_attr *attr, struct fid_fabric **fabric,
		      void *context)
{
	struct gprov_fabric *gprov_fab;
	struct fi_fabric_attr backend_attr;
	int ret;

	gprov_fab = calloc(1, sizeof(*gprov_fab));
	if (!gprov_fab)
		return -FI_ENOMEM;

	gprov_fab->fabric.fid.fclass = FI_CLASS_FABRIC;
	gprov_fab->fabric.fid.context = context;
	gprov_fab->fabric.fid.ops = &gprov_fabric_fi_ops;
	gprov_fab->fabric.ops = &gprov_fabric_ops;

	if (attr) {
		backend_attr = *attr;
		backend_attr.prov_name = gprov_active_backend;
		ret = fi_fabric(&backend_attr, &gprov_fab->backend_fabric,
				context);
	} else {
		ret = fi_fabric(attr, &gprov_fab->backend_fabric, context);
	}

	if (ret) {
		free(gprov_fab);
		return ret;
	}

	*fabric = &gprov_fab->fabric;
	return FI_SUCCESS;
}
