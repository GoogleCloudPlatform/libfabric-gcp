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

static inline struct fid_ep *gprov_to_backend_ep(struct fid_ep *ep)
{
	return container_of(ep, struct gprov_ep, ep)->backend_ep;
}

static inline struct fid_pep *gprov_to_backend_pep(struct fid_pep *pep)
{
	return container_of(pep, struct gprov_pep, pep)->backend_pep;
}

GPROV_DEFINE_FID_OPS(ep, gprov_ep, ep, backend_ep)

static ssize_t gprov_ep_cancel(fid_t fid, void *context)
{
	struct fid *backend_fid = gprov_to_backend_fid(fid);
	if (!backend_fid)
		return -FI_EINVAL;
	struct fid_ep *backend_ep =
		container_of(backend_fid, struct fid_ep, fid);
	if (!backend_ep->ops || !backend_ep->ops->cancel)
		return -FI_ENOSYS;
	return backend_ep->ops->cancel(&backend_ep->fid, context);
}

static int gprov_ep_getopt(fid_t fid, int level, int optname, void *optval,
			   size_t *optlen)
{
	struct fid *backend_fid = gprov_to_backend_fid(fid);
	if (!backend_fid)
		return -FI_EINVAL;
	struct fid_ep *backend_ep =
		container_of(backend_fid, struct fid_ep, fid);
	if (!backend_ep->ops || !backend_ep->ops->getopt)
		return -FI_ENOSYS;
	return backend_ep->ops->getopt(&backend_ep->fid, level, optname, optval,
				       optlen);
}

static int gprov_ep_setopt(fid_t fid, int level, int optname,
			   const void *optval, size_t optlen)
{
	struct fid *backend_fid = gprov_to_backend_fid(fid);
	if (!backend_fid)
		return -FI_EINVAL;
	struct fid_ep *backend_ep =
		container_of(backend_fid, struct fid_ep, fid);
	if (!backend_ep->ops || !backend_ep->ops->setopt)
		return -FI_ENOSYS;
	return backend_ep->ops->setopt(&backend_ep->fid, level, optname, optval,
				       optlen);
}

static struct fi_ops_ep gprov_ep_ops = {
	.size = sizeof(struct fi_ops_ep),
	.cancel = gprov_ep_cancel,
	.getopt = gprov_ep_getopt,
	.setopt = gprov_ep_setopt,
	.tx_ctx = fi_no_tx_ctx,
	.rx_ctx = fi_no_rx_ctx,
	.rx_size_left = fi_no_rx_size_left,
	.tx_size_left = fi_no_tx_size_left,
};

/* MSG OPS */
static ssize_t gprov_msg_recv(struct fid_ep *ep, void *buf, size_t len,
			      void *desc, fi_addr_t src_addr, void *context)
{
	return fi_recv(gprov_to_backend_ep(ep), buf, len, desc, src_addr,
		       context);
}

static ssize_t gprov_msg_recvv(struct fid_ep *ep, const struct iovec *iov,
			       void **desc, size_t count, fi_addr_t src_addr,
			       void *context)
{
	return fi_recvv(gprov_to_backend_ep(ep), iov, desc, count, src_addr,
			context);
}

static ssize_t gprov_msg_recvmsg(struct fid_ep *ep, const struct fi_msg *msg,
				 uint64_t flags)
{
	return fi_recvmsg(gprov_to_backend_ep(ep), msg, flags);
}

static ssize_t gprov_msg_send(struct fid_ep *ep, const void *buf, size_t len,
			      void *desc, fi_addr_t dest_addr, void *context)
{
	return fi_send(gprov_to_backend_ep(ep), buf, len, desc, dest_addr,
		       context);
}

static ssize_t gprov_msg_sendv(struct fid_ep *ep, const struct iovec *iov,
			       void **desc, size_t count, fi_addr_t dest_addr,
			       void *context)
{
	return fi_sendv(gprov_to_backend_ep(ep), iov, desc, count, dest_addr,
			context);
}

static ssize_t gprov_msg_sendmsg(struct fid_ep *ep, const struct fi_msg *msg,
				 uint64_t flags)
{
	return fi_sendmsg(gprov_to_backend_ep(ep), msg, flags);
}

static ssize_t gprov_msg_inject(struct fid_ep *ep, const void *buf, size_t len,
				fi_addr_t dest_addr)
{
	return fi_inject(gprov_to_backend_ep(ep), buf, len, dest_addr);
}

static ssize_t gprov_msg_senddata(struct fid_ep *ep, const void *buf,
				  size_t len, void *desc, uint64_t data,
				  fi_addr_t dest_addr, void *context)
{
	return fi_senddata(gprov_to_backend_ep(ep), buf, len, desc, data,
			   dest_addr, context);
}

static ssize_t gprov_msg_injectdata(struct fid_ep *ep, const void *buf,
				    size_t len, uint64_t data,
				    fi_addr_t dest_addr)
{
	return fi_injectdata(gprov_to_backend_ep(ep), buf, len, data,
			     dest_addr);
}

static struct fi_ops_msg gprov_msg_ops = {
	.size = sizeof(struct fi_ops_msg),
	.recv = gprov_msg_recv,
	.recvv = gprov_msg_recvv,
	.recvmsg = gprov_msg_recvmsg,
	.send = gprov_msg_send,
	.sendv = gprov_msg_sendv,
	.sendmsg = gprov_msg_sendmsg,
	.inject = gprov_msg_inject,
	.senddata = gprov_msg_senddata,
	.injectdata = gprov_msg_injectdata,
};

/* TAGGED OPS */
static ssize_t gprov_tagged_recv(struct fid_ep *ep, void *buf, size_t len,
				 void *desc, fi_addr_t src_addr, uint64_t tag,
				 uint64_t ignore, void *context)
{
	return fi_trecv(gprov_to_backend_ep(ep), buf, len, desc, src_addr, tag,
			ignore, context);
}

static ssize_t gprov_tagged_recvv(struct fid_ep *ep, const struct iovec *iov,
				  void **desc, size_t count, fi_addr_t src_addr,
				  uint64_t tag, uint64_t ignore, void *context)
{
	return fi_trecvv(gprov_to_backend_ep(ep), iov, desc, count, src_addr,
			 tag, ignore, context);
}

static ssize_t gprov_tagged_recvmsg(struct fid_ep *ep,
				    const struct fi_msg_tagged *msg,
				    uint64_t flags)
{
	return fi_trecvmsg(gprov_to_backend_ep(ep), msg, flags);
}

static ssize_t gprov_tagged_send(struct fid_ep *ep, const void *buf, size_t len,
				 void *desc, fi_addr_t dest_addr, uint64_t tag,
				 void *context)
{
	return fi_tsend(gprov_to_backend_ep(ep), buf, len, desc, dest_addr, tag,
			context);
}

static ssize_t gprov_tagged_sendv(struct fid_ep *ep, const struct iovec *iov,
				  void **desc, size_t count,
				  fi_addr_t dest_addr, uint64_t tag,
				  void *context)
{
	return fi_tsendv(gprov_to_backend_ep(ep), iov, desc, count, dest_addr,
			 tag, context);
}

static ssize_t gprov_tagged_sendmsg(struct fid_ep *ep,
				    const struct fi_msg_tagged *msg,
				    uint64_t flags)
{
	return fi_tsendmsg(gprov_to_backend_ep(ep), msg, flags);
}

static ssize_t gprov_tagged_inject(struct fid_ep *ep, const void *buf,
				   size_t len, fi_addr_t dest_addr,
				   uint64_t tag)
{
	return fi_tinject(gprov_to_backend_ep(ep), buf, len, dest_addr, tag);
}

static ssize_t gprov_tagged_senddata(struct fid_ep *ep, const void *buf,
				     size_t len, void *desc, uint64_t data,
				     fi_addr_t dest_addr, uint64_t tag,
				     void *context)
{
	return fi_tsenddata(gprov_to_backend_ep(ep), buf, len, desc, data,
			    dest_addr, tag, context);
}

static ssize_t gprov_tagged_injectdata(struct fid_ep *ep, const void *buf,
				       size_t len, uint64_t data,
				       fi_addr_t dest_addr, uint64_t tag)
{
	return fi_tinjectdata(gprov_to_backend_ep(ep), buf, len, data,
			      dest_addr, tag);
}

static struct fi_ops_tagged gprov_tagged_ops = {
	.size = sizeof(struct fi_ops_tagged),
	.recv = gprov_tagged_recv,
	.recvv = gprov_tagged_recvv,
	.recvmsg = gprov_tagged_recvmsg,
	.send = gprov_tagged_send,
	.sendv = gprov_tagged_sendv,
	.sendmsg = gprov_tagged_sendmsg,
	.inject = gprov_tagged_inject,
	.senddata = gprov_tagged_senddata,
	.injectdata = gprov_tagged_injectdata,
};

/* RMA OPS */
static ssize_t gprov_rma_read(struct fid_ep *ep, void *buf, size_t len,
			      void *desc, fi_addr_t src_addr, uint64_t addr,
			      uint64_t key, void *context)
{
	return fi_read(gprov_to_backend_ep(ep), buf, len, desc, src_addr, addr,
		       key, context);
}

static ssize_t gprov_rma_readv(struct fid_ep *ep, const struct iovec *iov,
			       void **desc, size_t count, fi_addr_t src_addr,
			       uint64_t addr, uint64_t key, void *context)
{
	return fi_readv(gprov_to_backend_ep(ep), iov, desc, count, src_addr,
			addr, key, context);
}

static ssize_t gprov_rma_readmsg(struct fid_ep *ep,
				 const struct fi_msg_rma *msg, uint64_t flags)
{
	return fi_readmsg(gprov_to_backend_ep(ep), msg, flags);
}

static ssize_t gprov_rma_write(struct fid_ep *ep, const void *buf, size_t len,
			       void *desc, fi_addr_t dest_addr, uint64_t addr,
			       uint64_t key, void *context)
{
	return fi_write(gprov_to_backend_ep(ep), buf, len, desc, dest_addr,
			addr, key, context);
}

static ssize_t gprov_rma_writev(struct fid_ep *ep, const struct iovec *iov,
				void **desc, size_t count, fi_addr_t dest_addr,
				uint64_t addr, uint64_t key, void *context)
{
	return fi_writev(gprov_to_backend_ep(ep), iov, desc, count, dest_addr,
			 addr, key, context);
}

static ssize_t gprov_rma_writemsg(struct fid_ep *ep,
				  const struct fi_msg_rma *msg, uint64_t flags)
{
	return fi_writemsg(gprov_to_backend_ep(ep), msg, flags);
}

static ssize_t gprov_rma_inject(struct fid_ep *ep, const void *buf, size_t len,
				fi_addr_t dest_addr, uint64_t addr,
				uint64_t key)
{
	return fi_inject_write(gprov_to_backend_ep(ep), buf, len, dest_addr,
			       addr, key);
}

static ssize_t gprov_rma_writedata(struct fid_ep *ep, const void *buf,
				   size_t len, void *desc, uint64_t data,
				   fi_addr_t dest_addr, uint64_t addr,
				   uint64_t key, void *context)
{
	return fi_writedata(gprov_to_backend_ep(ep), buf, len, desc, data,
			    dest_addr, addr, key, context);
}

static ssize_t gprov_rma_injectdata(struct fid_ep *ep, const void *buf,
				    size_t len, uint64_t data,
				    fi_addr_t dest_addr, uint64_t addr,
				    uint64_t key)
{
	return fi_inject_writedata(gprov_to_backend_ep(ep), buf, len, data,
				   dest_addr, addr, key);
}

static struct fi_ops_rma gprov_rma_ops = {
	.size = sizeof(struct fi_ops_rma),
	.read = gprov_rma_read,
	.readv = gprov_rma_readv,
	.readmsg = gprov_rma_readmsg,
	.write = gprov_rma_write,
	.writev = gprov_rma_writev,
	.writemsg = gprov_rma_writemsg,
	.inject = gprov_rma_inject,
	.writedata = gprov_rma_writedata,
	.injectdata = gprov_rma_injectdata,
};

/* ATOMIC OPS */
static ssize_t gprov_atomic_write(struct fid_ep *ep, const void *buf,
				  size_t count, void *desc, fi_addr_t dest_addr,
				  uint64_t addr, uint64_t key,
				  enum fi_datatype datatype, enum fi_op op,
				  void *context)
{
	return fi_atomic(gprov_to_backend_ep(ep), buf, count, desc, dest_addr,
			 addr, key, datatype, op, context);
}

static ssize_t gprov_atomic_writev(struct fid_ep *ep, const struct fi_ioc *iov,
				   void **desc, size_t count,
				   fi_addr_t dest_addr, uint64_t addr,
				   uint64_t key, enum fi_datatype datatype,
				   enum fi_op op, void *context)
{
	return fi_atomicv(gprov_to_backend_ep(ep), iov, desc, count, dest_addr,
			  addr, key, datatype, op, context);
}

static ssize_t gprov_atomic_writemsg(struct fid_ep *ep,
				     const struct fi_msg_atomic *msg,
				     uint64_t flags)
{
	return fi_atomicmsg(gprov_to_backend_ep(ep), msg, flags);
}

static ssize_t gprov_atomic_inject(struct fid_ep *ep, const void *buf,
				   size_t count, fi_addr_t dest_addr,
				   uint64_t addr, uint64_t key,
				   enum fi_datatype datatype, enum fi_op op)
{
	return fi_inject_atomic(gprov_to_backend_ep(ep), buf, count, dest_addr,
				addr, key, datatype, op);
}

static ssize_t gprov_atomic_readwrite(struct fid_ep *ep, const void *buf,
				      size_t count, void *desc, void *result,
				      void *result_desc, fi_addr_t dest_addr,
				      uint64_t addr, uint64_t key,
				      enum fi_datatype datatype, enum fi_op op,
				      void *context)
{
	return fi_fetch_atomic(gprov_to_backend_ep(ep), buf, count, desc,
			       result, result_desc, dest_addr, addr, key,
			       datatype, op, context);
}

static ssize_t gprov_atomic_readwritev(struct fid_ep *ep,
				       const struct fi_ioc *iov, void **desc,
				       size_t count, struct fi_ioc *resultv,
				       void **result_desc, size_t result_count,
				       fi_addr_t dest_addr, uint64_t addr,
				       uint64_t key, enum fi_datatype datatype,
				       enum fi_op op, void *context)
{
	return fi_fetch_atomicv(gprov_to_backend_ep(ep), iov, desc, count,
				resultv, result_desc, result_count, dest_addr,
				addr, key, datatype, op, context);
}

static ssize_t gprov_atomic_readwritemsg(struct fid_ep *ep,
					 const struct fi_msg_atomic *msg,
					 struct fi_ioc *resultv,
					 void **result_desc,
					 size_t result_count, uint64_t flags)
{
	return fi_fetch_atomicmsg(gprov_to_backend_ep(ep), msg, resultv,
				  result_desc, result_count, flags);
}

static ssize_t gprov_atomic_compwrite(struct fid_ep *ep, const void *buf,
				      size_t count, void *desc,
				      const void *compare, void *compare_desc,
				      void *result, void *result_desc,
				      fi_addr_t dest_addr, uint64_t addr,
				      uint64_t key, enum fi_datatype datatype,
				      enum fi_op op, void *context)
{
	return fi_compare_atomic(gprov_to_backend_ep(ep), buf, count, desc,
				 compare, compare_desc, result, result_desc,
				 dest_addr, addr, key, datatype, op, context);
}

static ssize_t gprov_atomic_compwritev(
	struct fid_ep *ep, const struct fi_ioc *iov, void **desc, size_t count,
	const struct fi_ioc *comparev, void **compare_desc,
	size_t compare_count, struct fi_ioc *resultv, void **result_desc,
	size_t result_count, fi_addr_t dest_addr, uint64_t addr, uint64_t key,
	enum fi_datatype datatype, enum fi_op op, void *context)
{
	return fi_compare_atomicv(gprov_to_backend_ep(ep), iov, desc, count,
				  comparev, compare_desc, compare_count,
				  resultv, result_desc, result_count, dest_addr,
				  addr, key, datatype, op, context);
}

static ssize_t
gprov_atomic_compwritemsg(struct fid_ep *ep, const struct fi_msg_atomic *msg,
			  const struct fi_ioc *comparev, void **compare_desc,
			  size_t compare_count, struct fi_ioc *resultv,
			  void **result_desc, size_t result_count,
			  uint64_t flags)
{
	return fi_compare_atomicmsg(gprov_to_backend_ep(ep), msg, comparev,
				    compare_desc, compare_count, resultv,
				    result_desc, result_count, flags);
}

static int gprov_atomic_writevalid(struct fid_ep *ep, enum fi_datatype datatype,
				   enum fi_op op, size_t *count)
{
	return fi_atomicvalid(gprov_to_backend_ep(ep), datatype, op, count);
}

static int gprov_atomic_readwritevalid(struct fid_ep *ep,
				       enum fi_datatype datatype, enum fi_op op,
				       size_t *count)
{
	return fi_fetch_atomicvalid(gprov_to_backend_ep(ep), datatype, op,
				    count);
}

static int gprov_atomic_compwritevalid(struct fid_ep *ep,
				       enum fi_datatype datatype, enum fi_op op,
				       size_t *count)
{
	return fi_compare_atomicvalid(gprov_to_backend_ep(ep), datatype, op,
				      count);
}

static struct fi_ops_atomic gprov_atomic_ops = {
	.size = sizeof(struct fi_ops_atomic),
	.write = gprov_atomic_write,
	.writev = gprov_atomic_writev,
	.writemsg = gprov_atomic_writemsg,
	.inject = gprov_atomic_inject,
	.readwrite = gprov_atomic_readwrite,
	.readwritev = gprov_atomic_readwritev,
	.readwritemsg = gprov_atomic_readwritemsg,
	.compwrite = gprov_atomic_compwrite,
	.compwritev = gprov_atomic_compwritev,
	.compwritemsg = gprov_atomic_compwritemsg,
	.writevalid = gprov_atomic_writevalid,
	.readwritevalid = gprov_atomic_readwritevalid,
	.compwritevalid = gprov_atomic_compwritevalid,
};

/* CM OPS */
static int gprov_cm_setname(fid_t fid, void *addr, size_t addrlen)
{
	return fi_setname(gprov_to_backend_fid(fid), addr, addrlen);
}

static int gprov_cm_getname(fid_t fid, void *addr, size_t *addrlen)
{
	return fi_getname(gprov_to_backend_fid(fid), addr, addrlen);
}

static int gprov_cm_getpeer(struct fid_ep *ep, void *addr, size_t *addrlen)
{
	return fi_getpeer(gprov_to_backend_ep(ep), addr, addrlen);
}

static int gprov_cm_connect(struct fid_ep *ep, const void *addr,
			    const void *param, size_t paramlen)
{
	return fi_connect(gprov_to_backend_ep(ep), addr, param, paramlen);
}

static int gprov_cm_listen(struct fid_pep *pep)
{
	return fi_listen(container_of(pep, struct gprov_pep, pep)->backend_pep);
}

static int gprov_cm_accept(struct fid_ep *ep, const void *param,
			   size_t paramlen)
{
	return fi_accept(gprov_to_backend_ep(ep), param, paramlen);
}

static int gprov_cm_reject(struct fid_pep *pep, fid_t handle, const void *param,
			   size_t paramlen)
{
	return fi_reject(container_of(pep, struct gprov_pep, pep)->backend_pep,
			 handle, param, paramlen);
}

static int gprov_cm_shutdown(struct fid_ep *ep, uint64_t flags)
{
	return fi_shutdown(gprov_to_backend_ep(ep), flags);
}

static int gprov_cm_join(struct fid_ep *ep, const void *addr, uint64_t flags,
			 struct fid_mc **mc, void *context)
{
	return fi_join(gprov_to_backend_ep(ep), addr, flags, mc, context);
}

static struct fi_ops_cm gprov_cm_ops = {
	.size = sizeof(struct fi_ops_cm),
	.setname = gprov_cm_setname,
	.getname = gprov_cm_getname,
	.getpeer = gprov_cm_getpeer,
	.connect = gprov_cm_connect,
	.listen = gprov_cm_listen,
	.accept = gprov_cm_accept,
	.reject = gprov_cm_reject,
	.shutdown = gprov_cm_shutdown,
	.join = gprov_cm_join,
};

int gprov_ep_open(struct fid_domain *domain, struct fi_info *info,
		  struct fid_ep **ep, void *context)
{
	struct gprov_domain *gprov_dom =
		container_of(domain, struct gprov_domain, domain);
	struct gprov_ep *gprov_ep;
	struct fi_info *backend_info = NULL;
	int ret;

	gprov_ep = calloc(1, sizeof(*gprov_ep));
	if (!gprov_ep)
		return -FI_ENOMEM;

	gprov_ep->domain = gprov_dom;
	gprov_ep->ep.fid.fclass = FI_CLASS_EP;
	gprov_ep->ep.fid.context = context;
	gprov_ep->ep.fid.ops = &gprov_ep_fi_ops;
	gprov_ep->ep.ops = &gprov_ep_ops;
	gprov_ep->ep.msg = &gprov_msg_ops;
	gprov_ep->ep.tagged = &gprov_tagged_ops;
	gprov_ep->ep.rma = &gprov_rma_ops;
	gprov_ep->ep.atomic = &gprov_atomic_ops;
	gprov_ep->ep.cm = &gprov_cm_ops;

	if (info) {
		backend_info = fi_dupinfo(info);
		if (backend_info && backend_info->fabric_attr) {
			free(backend_info->fabric_attr->prov_name);
			backend_info->fabric_attr->prov_name =
				strdup(gprov_active_backend);
		}
	}

	ret = fi_endpoint(gprov_dom->backend_domain,
			  backend_info ? backend_info : info,
			  &gprov_ep->backend_ep, context);
	if (backend_info)
		fi_freeinfo(backend_info);

	if (ret) {
		free(gprov_ep);
		return ret;
	}

	*ep = &gprov_ep->ep;
	return FI_SUCCESS;
}

GPROV_DEFINE_FID_OPS(pep, gprov_pep, pep, backend_pep)

int gprov_pep_open(struct fid_fabric *fabric, struct fi_info *info,
		   struct fid_pep **pep, void *context)
{
	struct gprov_fabric *gprov_fab =
		container_of(fabric, struct gprov_fabric, fabric);
	struct gprov_pep *gprov_pep;
	struct fi_info *backend_info = NULL;
	int ret;

	gprov_pep = calloc(1, sizeof(*gprov_pep));
	if (!gprov_pep)
		return -FI_ENOMEM;

	gprov_pep->fabric = gprov_fab;
	gprov_pep->pep.fid.fclass = FI_CLASS_PEP;
	gprov_pep->pep.fid.context = context;
	gprov_pep->pep.fid.ops = &gprov_pep_fi_ops;
	gprov_pep->pep.ops = &gprov_ep_ops;
	gprov_pep->pep.cm = &gprov_cm_ops;

	if (info) {
		backend_info = fi_dupinfo(info);
		if (backend_info && backend_info->fabric_attr) {
			free(backend_info->fabric_attr->prov_name);
			backend_info->fabric_attr->prov_name =
				strdup(gprov_active_backend);
		}
	}

	ret = fi_passive_ep(gprov_fab->backend_fabric,
			    backend_info ? backend_info : info,
			    &gprov_pep->backend_pep, context);
	if (backend_info)
		fi_freeinfo(backend_info);

	if (ret) {
		free(gprov_pep);
		return ret;
	}

	*pep = &gprov_pep->pep;
	return FI_SUCCESS;
}
