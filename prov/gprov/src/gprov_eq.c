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
#include <rdma/fi_eq.h>

GPROV_DEFINE_FID_OPS(eq, gprov_eq, eq, backend_eq)

static inline struct fid_eq *gprov_to_backend_eq(struct fid_eq *eq)
{
	return container_of(eq, struct gprov_eq, eq)->backend_eq;
}

static ssize_t gprov_eq_read(struct fid_eq *eq, uint32_t *event, void *buf,
			     size_t len, uint64_t flags)
{
	return fi_eq_read(gprov_to_backend_eq(eq), event, buf, len, flags);
}

static ssize_t gprov_eq_sread(struct fid_eq *eq, uint32_t *event, void *buf,
			      size_t len, int timeout, uint64_t flags)
{
	return fi_eq_sread(gprov_to_backend_eq(eq), event, buf, len, timeout,
			   flags);
}

static ssize_t gprov_eq_write(struct fid_eq *eq, uint32_t event,
			      const void *buf, size_t len, uint64_t flags)
{
	return fi_eq_write(gprov_to_backend_eq(eq), event, buf, len, flags);
}

static ssize_t gprov_eq_readerr(struct fid_eq *eq, struct fi_eq_err_entry *buf,
				uint64_t flags)
{
	return fi_eq_readerr(gprov_to_backend_eq(eq), buf, flags);
}

static const char *gprov_eq_strerror(struct fid_eq *eq, int prov_errno,
				     const void *err_data, char *buf,
				     size_t len)
{
	return fi_eq_strerror(gprov_to_backend_eq(eq), prov_errno, err_data,
			      buf, len);
}

static struct fi_ops_eq gprov_eq_ops = {
	.size = sizeof(struct fi_ops_eq),
	.read = gprov_eq_read,
	.sread = gprov_eq_sread,
	.write = gprov_eq_write,
	.readerr = gprov_eq_readerr,
	.strerror = gprov_eq_strerror,
};

int gprov_eq_open(struct fid_fabric *fabric, struct fi_eq_attr *attr,
		  struct fid_eq **eq, void *context)
{
	struct gprov_fabric *gprov_fab =
		container_of(fabric, struct gprov_fabric, fabric);
	struct gprov_eq *gprov_eq;
	int ret;

	gprov_eq = calloc(1, sizeof(*gprov_eq));
	if (!gprov_eq)
		return -FI_ENOMEM;

	gprov_eq->fabric = gprov_fab;
	gprov_eq->eq.fid.fclass = FI_CLASS_EQ;
	gprov_eq->eq.fid.context = context;
	gprov_eq->eq.fid.ops = &gprov_eq_fi_ops;
	gprov_eq->eq.ops = &gprov_eq_ops;

	ret = fi_eq_open(gprov_fab->backend_fabric, attr, &gprov_eq->backend_eq,
			 context);
	if (ret) {
		free(gprov_eq);
		return ret;
	}

	*eq = &gprov_eq->eq;
	return FI_SUCCESS;
}
