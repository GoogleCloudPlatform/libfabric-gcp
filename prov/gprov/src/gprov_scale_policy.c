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
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <ofi_prov.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#ifndef NAME_MAX
#define NAME_MAX 255
#endif

/* Policy overcommit ceiling inside the oversubscription-sensitive window */
#define GPROV_MAX_OVERCOMMIT_FACTOR 2ULL

static char gprov_process_basename[NAME_MAX + 1];

void gprov_set_process_argv0(const char *argv0)
{
	const char *base = gprov_path_basename(argv0);
	size_t len;

	if (!base) {
		gprov_process_basename[0] = '\0';
		return;
	}

	len = strlen(base);
	if (len >= sizeof(gprov_process_basename)) {
		gprov_process_basename[0] = '\0';
		return;
	}

	memcpy(gprov_process_basename, base, len + 1);
}

const char *gprov_match_starccm_binary(const char *path)
{
	static const char *const starccm_binaries[] = {
		"star-ccm+",
		"starccm+",
		"starccm+.bin",
	};
	const char *base = gprov_path_basename(path);

	if (!base)
		return NULL;

	for (size_t i = 0; i < count_of(starccm_binaries); i++) {
		if (strcmp(base, starccm_binaries[i]) == 0)
			return starccm_binaries[i];
	}

	return NULL;
}

static bool gprov_read_proc_cmdline_argv0(char *buf, size_t buf_sz)
{
	int fd;
	int flags = O_RDONLY;
	size_t total = 0;

	if (!buf || buf_sz < 2)
		return false;

#ifdef O_CLOEXEC
	flags |= O_CLOEXEC;
#endif
	fd = open("/proc/self/cmdline", flags);
	if (fd < 0)
		return false;

	while (total < buf_sz - 1) {
		ssize_t n = read(fd, buf + total, buf_sz - 1 - total);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			return false;
		}
		if (n == 0)
			break;
		if (memchr(buf + total, '\0', (size_t) n) != NULL) {
			total += (size_t) n;
			close(fd);
			buf[total] = '\0';
			return buf[0] != '\0';
		}
		total += (size_t) n;
	}
	close(fd);

	if (total == 0 || total >= buf_sz - 1)
		return false;

	buf[total] = '\0';
	return true;
}

/*
 * Detects whether the current process is a Star-CCM+ binary using a 3-layer
 * fallback:
 *  1. Constructor-captured argv[0] basename (gprov_process_basename).
 *  2. /proc/self/cmdline argv[0] (only if layer 1 did not capture a basename,
 *     e.g. loader did not pass (argc, argv) to the constructor).
 *  3. readlink("/proc/self/exe") (only if neither argv[0] layer matched, e.g.
 *     a wrapper rewrote argv[0] when launching star-ccm+).
 */
const char *gprov_detect_starccm_app(void)
{
	static const char deleted_suffix[] = " (deleted)";
	const size_t deleted_len = sizeof(deleted_suffix) - 1;
	const char *match;
	char path_buf[PATH_MAX];
	ssize_t len;

	if (gprov_process_basename[0] != '\0') {
		match = gprov_match_starccm_binary(gprov_process_basename);
		if (match != NULL)
			return match;
	} else if (gprov_read_proc_cmdline_argv0(path_buf, sizeof(path_buf))) {
		match = gprov_match_starccm_binary(path_buf);
		if (match != NULL)
			return match;
	}

	len = readlink("/proc/self/exe", path_buf, sizeof(path_buf) - 1);
	if (len > 0 && (size_t) len < sizeof(path_buf) - 1) {
		path_buf[len] = '\0';
		if ((size_t) len > deleted_len &&
		    strcmp(path_buf + len - deleted_len, deleted_suffix) == 0)
			path_buf[len - deleted_len] = '\0';

		match = gprov_match_starccm_binary(path_buf);
		if (match != NULL)
			return match;
	}

	return NULL;
}

static bool gprov_parse_u64_env(const char *name, uint64_t *out)
{
	const char *s = getenv(name);
	char *end = NULL;
	unsigned long long val;

	if (!s)
		return false;
	while (isspace((unsigned char) *s))
		s++;
	if (!isdigit((unsigned char) *s))
		return false;

	errno = 0;
	val = strtoull(s, &end, 10);
	if (errno != 0)
		return false;

	while (isspace((unsigned char) *end))
		end++;
	if (*end != '\0')
		return false;

	*out = (uint64_t) val;
	return true;
}

static uint64_t gprov_calc_cc(uint64_t total_ranks, uint64_t ppn)
{
	uint64_t remote;

	if (ppn == 0 || ppn >= total_ranks)
		return 0;

	remote = total_ranks - ppn;
	if (ppn > UINT64_MAX / remote)
		return UINT64_MAX;

	return ppn * remote;
}

uint32_t gprov_get_arch_cores(void)
{
	int cores = 0;
	if (fi_param_get_int(&gprov_prov, "arch_cores", &cores) == FI_SUCCESS &&
	    cores > 0)
		return (uint32_t) cores;

	long nprocs = ofi_sysconf(_SC_NPROCESSORS_ONLN);
	if (nprocs > 0)
		return (uint32_t) nprocs;

	return GPROV_DEFAULT_ARCH_CORES;
}

uint64_t gprov_get_max_qp_threshold(void)
{
	int max_qp = 0;
	if (fi_param_get_int(&gprov_prov, "max_qp", &max_qp) == FI_SUCCESS &&
	    max_qp > 0)
		return (uint64_t) max_qp;

	return GPROV_DEFAULT_MAX_QP;
}

/*
 * Computes a cluster-global upper bound on PPN_eff on homogeneous nodes
 * (zero split-brain). Outside the oversubscription-sensitive window, bounds
 * PPN by 1x cores; inside the window where cc(1xC) < max_qp <= cc(R/2),
 * bounds PPN by the 2x overcommit policy cap min(2 * C, floor(R / 2)).
 */
static uint32_t gprov_worst_case_ppn(uint64_t ranks, uint64_t max_qp)
{
	uint32_t arch_cores = gprov_get_arch_cores();
	uint64_t p_peak, p_1x, p_eff;

	if (ranks <= 1)
		return 1;

	/* Global peak of f(p) = p * (R - p) is at floor(R / 2) */
	p_peak = ranks / 2;
	p_1x = (arch_cores < p_peak) ? arch_cores : p_peak;
	p_eff = p_1x;

	/*
	 * Oversubscription only affects backend choice inside the window where
	 * 1x cores stays below max_qp while the unconstrained peak reaches
	 * max_qp. Apply the 2x overcommit cap exclusively inside that window.
	 */
	if (gprov_calc_cc(ranks, p_1x) < max_qp &&
	    gprov_calc_cc(ranks, p_peak) >= max_qp) {
		uint64_t p_2x =
			(uint64_t) arch_cores * GPROV_MAX_OVERCOMMIT_FACTOR;
		p_eff = (p_2x < p_peak) ? p_2x : p_peak;
	}

	return (p_eff > UINT32_MAX) ? UINT32_MAX : (uint32_t) p_eff;
}

int gprov_evaluate_scale_policy(struct gprov_topology *topo)
{
	uint64_t ranks = 0;
	const char *starccm_app;

	memset(topo, 0, sizeof(*topo));
	topo->max_qp = gprov_get_max_qp_threshold();

	/*
	 * Evaluate inner MPI launchers before direct Slurm so 1-daemon-per-node
	 * srun bootstrap steps (Hydra / Open MPI) do not mask real rank counts.
	 * Every launcher feeds its cluster-global rank count into the same
	 * gprov_worst_case_ppn() policy.
	 */

	/* Level 1: Open MPI / PRRTE Launcher */
	if ((gprov_parse_u64_env("OMPI_COMM_WORLD_SIZE", &ranks) &&
	     ranks > 0) ||
	    (gprov_parse_u64_env("PMIX_SIZE", &ranks) && ranks > 0)) {
		topo->launcher = GPROV_LAUNCHER_OPENMPI;
		topo->total_ranks = ranks;
		topo->ppn_eff = gprov_worst_case_ppn(ranks, topo->max_qp);
		goto compute_decision;
	}

	/* Level 2: Intel MPI / Hydra Launcher */
	if ((gprov_parse_u64_env("PMI_SIZE", &ranks) && ranks > 0) ||
	    (gprov_parse_u64_env("MPI_NRANKS", &ranks) && ranks > 0)) {
		topo->launcher = GPROV_LAUNCHER_INTELMPI;
		topo->total_ranks = ranks;
		topo->ppn_eff = gprov_worst_case_ppn(ranks, topo->max_qp);
		goto compute_decision;
	}

	/*
	 * Level 3: Direct Slurm Launcher.
	 * Use SLURM_STEP_NUM_TASKS (always set to the active step's global
	 * task count by Slurm's env_array_for_step(), even under
	 * --preserve-env and hetjob) rather than SLURM_NTASKS/SLURM_NPROCS,
	 * which can hold stale outer salloc/sbatch allocation counts.
	 */
	if (gprov_parse_u64_env("SLURM_STEP_NUM_TASKS", &ranks) && ranks > 0) {
		topo->launcher = GPROV_LAUNCHER_SLURM;
		topo->total_ranks = ranks;
		topo->ppn_eff = gprov_worst_case_ppn(ranks, topo->max_qp);
		goto compute_decision;
	}

	/* Level 4: Standalone Baseline */
	topo->launcher = GPROV_LAUNCHER_STANDALONE;
	topo->total_ranks = 1;
	topo->ppn_eff = 1;
	topo->connection_ceiling = 0;
	topo->auto_selected_mode = GPROV_MODE_RXM;
	goto apply_app_policy;

compute_decision:
	if (topo->total_ranks == 0)
		topo->total_ranks = 1;
	if (topo->ppn_eff == 0)
		topo->ppn_eff = 1;
	if (topo->ppn_eff > topo->total_ranks)
		topo->ppn_eff = (uint32_t) topo->total_ranks;

	/* CC = PPN_eff * (R - PPN_eff) */
	topo->connection_ceiling =
		gprov_calc_cc(topo->total_ranks, topo->ppn_eff);

	if (topo->connection_ceiling < topo->max_qp) {
		topo->auto_selected_mode = GPROV_MODE_RXM;
	} else {
		topo->auto_selected_mode = GPROV_MODE_PSM3;
	}

apply_app_policy:
	starccm_app = gprov_detect_starccm_app();
	if (starccm_app != NULL) {
		topo->app_override = true;
		topo->app_name = starccm_app;
		topo->auto_selected_mode = GPROV_MODE_PSM3;
	}

	return 0;
}
