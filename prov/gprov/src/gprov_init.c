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
#include "gprov_tuning.h"
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <ofi_prov.h>
#include <ofi_str.h>
#include <unistd.h>

char gprov_active_backend[64] = "psm3";
extern struct fi_provider gprov_prov;

static uint32_t gprov_surviving_mask = GPROV_MASK_ALL;
static bool gprov_skip_env_injection = false;

bool gprov_is_env_injection_skipped(void)
{
	return gprov_skip_env_injection;
}

/*
 * Evaluates a single positive provider specification in FI_PROVIDER
 * (strict bottom-up core;util layering, no ';^' exclusions).
 */
static uint32_t gprov_parse_env_single_spec(const char *spec)
{
	size_t count = 0;
	char **tokens;
	uint32_t pos_mask = 0;

	if (!spec || *spec == '\0')
		return 0;

	tokens = ofi_split_and_alloc(spec, ";", &count);
	if (!tokens || count == 0) {
		ofi_free_string_array(tokens);
		return 0;
	}

	if (count == 1) {
		if (!strcasecmp(tokens[0], "gprov"))
			pos_mask = GPROV_MASK_ALL;
	} else if (count == 2) {
		if (!strcasecmp(tokens[0], "psm3") &&
		    !strcasecmp(tokens[1], "gprov"))
			pos_mask = GPROV_MASK_PSM3;
	} else if (count == 3) {
		if (!strcasecmp(tokens[0], "verbs") &&
		    !strcasecmp(tokens[1], "ofi_rxm") &&
		    !strcasecmp(tokens[2], "gprov"))
			pos_mask = GPROV_MASK_RXM;
	}

	ofi_free_string_array(tokens);
	return pos_mask;
}

/*
 * Parses an FI_PROVIDER filter string (comma-separated list with optional
 * single leading '^' negation, matching ofi_create_filter) into a 2-bit
 * gprov backend bitmask (GPROV_MASK_PSM3 | GPROV_MASK_RXM).
 */
uint32_t gprov_parse_env_filter_mask(const char *filter)
{
	size_t count = 0;
	char **items;
	uint32_t mask;

	if (!filter || *filter == '\0')
		return GPROV_MASK_ALL;

	if (filter[0] == '^') {
		mask = GPROV_MASK_ALL;
		items = ofi_split_and_alloc(filter + 1, ",", &count);
		if (!items)
			return GPROV_MASK_ALL;

		for (size_t i = 0; i < count; i++) {
			const char *tok = items[i];

			if (*tok == '^')
				tok++;
			if (!strcasecmp(tok, "gprov")) {
				mask = 0;
			} else if (!strcasecmp(tok, "psm3") ||
				   !strcasecmp(tok, "psm3;gprov")) {
				mask &= ~GPROV_MASK_PSM3;
			} else if (!strcasecmp(tok, "verbs") ||
				   !strcasecmp(tok, "ofi_rxm") ||
				   !strcasecmp(tok, "verbs;ofi_rxm") ||
				   !strcasecmp(tok, "verbs;ofi_rxm;gprov")) {
				mask &= ~GPROV_MASK_RXM;
			}
		}
		ofi_free_string_array(items);
		return mask;
	}

	mask = 0;
	items = ofi_split_and_alloc(filter, ",", &count);
	if (!items)
		return 0;

	for (size_t i = 0; i < count; i++)
		mask |= gprov_parse_env_single_spec(items[i]);

	ofi_free_string_array(items);
	return mask;
}

/*
 * Parses a hints->fabric_attr->prov_name string (from I_MPI_OFI_PROVIDER,
 * CLI -p/--provider, or fi_getinfo hints, matching ofi_layering_ok) into a
 * 2-bit gprov backend bitmask (GPROV_MASK_PSM3 | GPROV_MASK_RXM).
 */
uint32_t gprov_parse_hint_mask(const char *hint)
{
	size_t count = 0;
	char **tokens;
	uint32_t pos_mask = 0;
	ssize_t i;
	size_t pos_cnt;

	if (!hint || *hint == '\0')
		return GPROV_MASK_ALL;

	/* fi_getinfo() only splits hints->fabric_attr->prov_name on ';' */
	if (strchr(hint, ',') != NULL)
		return 0;

	tokens = ofi_split_and_alloc(hint, ";", &count);
	if (!tokens || count == 0) {
		ofi_free_string_array(tokens);
		return 0;
	}

	/* Excluded providers ('^') must be at the end, as in ofi_layering_ok */
	for (i = (ssize_t) count - 1; i >= 0; i--) {
		if (tokens[i][0] != '^')
			break;
		if (!strcasecmp(&tokens[i][1], "gprov")) {
			ofi_free_string_array(tokens);
			return 0;
		}
	}

	pos_cnt = (size_t) (i + 1);
	if (pos_cnt == 0) {
		pos_mask = GPROV_MASK_ALL;
	} else if (pos_cnt == 1) {
		if (!strcasecmp(tokens[0], "gprov"))
			pos_mask = GPROV_MASK_ALL;
	} else if (pos_cnt == 2) {
		if (!strcasecmp(tokens[0], "psm3") &&
		    !strcasecmp(tokens[1], "gprov"))
			pos_mask = GPROV_MASK_PSM3;
	} else if (pos_cnt == 3) {
		if (!strcasecmp(tokens[0], "verbs") &&
		    !strcasecmp(tokens[1], "ofi_rxm") &&
		    !strcasecmp(tokens[2], "gprov"))
			pos_mask = GPROV_MASK_RXM;
	}

	ofi_free_string_array(tokens);
	return pos_mask;
}

/*
 * Extracts -p / --provider from argv exclusively for Libfabric fi_* binaries
 * without mutating getopt state.
 */
static const char *gprov_get_cli_prov(int argc, char **argv)
{
	const char *prog;
	const char *prov = NULL;

	if (argc <= 1 || !argv)
		return NULL;

	prog = gprov_path_basename(argv[0]);
	if (!prog ||
	    (strncmp(prog, "fi_", 3) != 0 && strncmp(prog, "lt-fi_", 6) != 0))
		return NULL;

	for (int i = 1; i < argc && argv[i]; i++) {
		if (strcmp(argv[i], "--") == 0)
			break;
		if (strcmp(argv[i], "-p") == 0 ||
		    strcmp(argv[i], "--provider") == 0) {
			if (i + 1 < argc && argv[i + 1])
				prov = argv[++i];
		} else if (strncmp(argv[i], "-p", 2) == 0 &&
			   argv[i][2] != '\0') {
			prov = &argv[i][2];
		} else if (strncmp(argv[i], "--provider=", 11) == 0 &&
			   argv[i][11] != '\0') {
			prov = &argv[i][11];
		}
	}
	return prov;
}

static void gprov_set_fi_provider_for_mask(uint32_t mask)
{
	if (mask == GPROV_MASK_ALL)
		setenv("FI_PROVIDER", "gprov,psm3;gprov,verbs;ofi_rxm;gprov",
		       1);
	else if (mask == GPROV_MASK_PSM3)
		setenv("FI_PROVIDER", "gprov,psm3;gprov", 1);
	else if (mask == GPROV_MASK_RXM)
		setenv("FI_PROVIDER", "gprov,verbs;ofi_rxm;gprov", 1);
}

/*
 * Evaluates the intersection of FI_PROVIDER, I_MPI_OFI_PROVIDER, and CLI
 * -p/--provider (for fi_* binaries) before fi_ini() latches prov_filter.
 * Whenever at least one gprov backend survives in the intersection,
 * FI_PROVIDER is rewritten to expose exclusively those surviving gprov
 * backends.
 */
static __attribute__((constructor)) void gprov_init_env_filter(int argc,
							       char **argv)
{
	const char *fi_env = getenv("FI_PROVIDER");
	const char *impi_env = getenv("I_MPI_OFI_PROVIDER");
	const char *cli_prov = gprov_get_cli_prov(argc, argv);
	uint32_t fi_mask = gprov_parse_env_filter_mask(fi_env);
	uint32_t impi_mask = gprov_parse_hint_mask(impi_env);
	uint32_t cli_mask = gprov_parse_hint_mask(cli_prov);

	if (argc > 0 && argv && argv[0])
		gprov_set_process_argv0(argv[0]);

	gprov_surviving_mask = fi_mask & impi_mask & cli_mask;

	if (gprov_surviving_mask != 0) {
		gprov_skip_env_injection = false;
		gprov_set_fi_provider_for_mask(gprov_surviving_mask);
	} else {
		gprov_skip_env_injection = true;
	}
}

struct gprov_backend_desc {
	const char *name;
	const char *prov_name;
};

static void gprov_psm3_prepare_hints(struct fi_info *hints)
{
	if (hints && hints->ep_attr &&
	    (hints->ep_attr->type == FI_EP_MSG ||
	     hints->ep_attr->type == FI_EP_UNSPEC))
		hints->ep_attr->type = FI_EP_RDM;
}

static void gprov_rxm_prepare_hints(struct fi_info *hints)
{
	if (hints) {
		if (hints->ep_attr && (hints->ep_attr->type == FI_EP_MSG ||
				       hints->ep_attr->type == FI_EP_UNSPEC))
			hints->ep_attr->type = FI_EP_RDM;
		hints->caps &= ~(FI_ATOMICS | FI_RMA);
	}
}

static struct gprov_backend_desc backends[] = {
	{"psm3", "psm3"},
	{"rxm", "verbs;ofi_rxm"},
};

/*
 * Reads and strictly validates FI_GPROV_MODE.
 * Returns 1 and writes *mode_out when explicitly set to 0 or 1.
 * Returns 0 when unset, or when set to an invalid value (after logging WARN).
 */
static int gprov_get_mode_override(int *mode_out)
{
	const char *env_str = getenv("FI_GPROV_MODE");
	int mode = GPROV_MODE_AUTO;
	int ret;

	if (env_str != NULL) {
		char *endptr = NULL;
		long val;

		errno = 0;
		val = strtol(env_str, &endptr, 10);
		if (errno != 0 || endptr == env_str || *endptr != '\0' ||
		    (val != GPROV_MODE_RXM && val != GPROV_MODE_PSM3)) {
			GPROV_WARN("Invalid FI_GPROV_MODE value '%s' "
				   "(expected 0 or 1). Falling back to "
				   "auto-selection.",
				   env_str);
			return 0;
		}
		*mode_out = (int) val;
		return 1;
	}

	ret = fi_param_get_int(&gprov_prov, "mode", &mode);
	if (ret != FI_SUCCESS)
		return 0;

	if (mode != GPROV_MODE_RXM && mode != GPROV_MODE_PSM3) {
		GPROV_WARN("Invalid FI_GPROV_MODE value %d (expected 0 or 1). "
			   "Falling back to auto-selection.",
			   mode);
		return 0;
	}

	*mode_out = mode;
	return 1;
}

int gprov_resolve_backend(uint32_t version, const char *node,
			  const char *service, uint64_t flags,
			  const struct fi_info *hints, struct fi_info **info)
{
	GPROV_LOG("GPROV resolve backend entry.");

	int start_idx = 0;
	int end_idx = count_of(backends);
	uint32_t eff_mask = gprov_surviving_mask;

	if (eff_mask == 0)
		return -FI_ENODATA;

	/* Ensure query targets gprov and intersect with explicit hint if
	 * present */
	if (hints && hints->fabric_attr && hints->fabric_attr->prov_name) {
		const char *name = hints->fabric_attr->prov_name;
		uint32_t hint_mask = gprov_parse_hint_mask(name);

		eff_mask &= hint_mask;
		if (eff_mask == 0)
			return -FI_ENODATA;
	}

	/* FI_GPROV_MODE overrides with highest priority: 0 -> verbs;rxm, 1 ->
	 * psm3 */
	int mode = GPROV_MODE_AUTO;
	if (gprov_get_mode_override(&mode)) {
		if (mode == GPROV_MODE_RXM) {
			if (!(eff_mask & GPROV_MASK_RXM))
				return -FI_ENODATA;
			start_idx = 1;
			end_idx = 2;
			GPROV_LOG("FI_GPROV_MODE selects verbs;ofi_rxm "
				  "(mode 0)");
		} else if (mode == GPROV_MODE_PSM3) {
			if (!(eff_mask & GPROV_MASK_PSM3))
				return -FI_ENODATA;
			start_idx = 0;
			end_idx = 1;
			GPROV_LOG("FI_GPROV_MODE selects psm3 (mode 1)");
		}
	} else {
		if (eff_mask == GPROV_MASK_PSM3) {
			start_idx = 0;
			end_idx = 1;
			GPROV_LOG("Filter/hint intersection selects psm3 "
				  "backend");
		} else if (eff_mask == GPROV_MASK_RXM) {
			start_idx = 1;
			end_idx = 2;
			GPROV_LOG("Filter/hint intersection selects rxm "
				  "backend");
		} else {
			struct gprov_topology topo;
			const char *selected_desc;

			gprov_evaluate_scale_policy(&topo);

			if (topo.auto_selected_mode == GPROV_MODE_RXM) {
				start_idx = 1;
				end_idx = 2;
				selected_desc = "verbs;ofi_rxm (mode 0)";
			} else {
				start_idx = 0;
				end_idx = 1;
				selected_desc = "psm3 (mode 1)";
			}

			if (topo.app_override) {
				GPROV_LOG("Application-aware auto-selection: "
					  "app=%s (launcher=%d, R=%" PRIu64
					  ", PPN_eff=%" PRIu32 ", CC=%" PRIu64
					  ", MaxQP=%" PRIu64 ") -> Selected %s",
					  topo.app_name ? topo.app_name :
							  "unknown",
					  topo.launcher, topo.total_ranks,
					  topo.ppn_eff, topo.connection_ceiling,
					  topo.max_qp, selected_desc);
			} else if (topo.auto_selected_mode == GPROV_MODE_RXM) {
				GPROV_LOG("Scale-aware auto-selection: "
					  "launcher=%d, R=%" PRIu64
					  ", PPN_eff=%" PRIu32 ", CC=%" PRIu64
					  " < MaxQP=%" PRIu64 " -> Selected %s",
					  topo.launcher, topo.total_ranks,
					  topo.ppn_eff, topo.connection_ceiling,
					  topo.max_qp, selected_desc);
			} else {
				GPROV_LOG("Scale-aware auto-selection: "
					  "launcher=%d, R=%" PRIu64
					  ", PPN_eff=%" PRIu32 ", CC=%" PRIu64
					  " >= MaxQP=%" PRIu64
					  " -> Selected %s",
					  topo.launcher, topo.total_ranks,
					  topo.ppn_eff, topo.connection_ceiling,
					  topo.max_qp, selected_desc);
			}
		}
	}

	struct fi_info *backend_info = NULL;
	int ret = -FI_ENODEV;

	for (int b = start_idx; b < end_idx; b++) {
		struct gprov_backend_desc *desc = &backends[b];
		GPROV_LOG("Probing backend: %s (%s)", desc->name,
			  desc->prov_name);

		struct fi_info *new_hints =
			hints ? fi_dupinfo(hints) : fi_allocinfo();

		if (!new_hints) {
			ret = -FI_ENOMEM;
			break;
		}

		if (!hints)
			new_hints->mode = FI_CONTEXT;

		if (!new_hints->fabric_attr) {
			new_hints->fabric_attr =
				calloc(1, sizeof(*new_hints->fabric_attr));
			if (!new_hints->fabric_attr) {
				fi_freeinfo(new_hints);
				ret = -FI_ENOMEM;
				break;
			}
		}

		free(new_hints->fabric_attr->prov_name);
		new_hints->fabric_attr->prov_name = strdup(desc->prov_name);
		if (!new_hints->fabric_attr->prov_name) {
			fi_freeinfo(new_hints);
			ret = -FI_ENOMEM;
			break;
		}

		if (!strcmp(desc->name, "psm3")) {
			gprov_psm3_prepare_hints(new_hints);
		} else if (!strcmp(desc->name, "rxm")) {
			gprov_rxm_prepare_hints(new_hints);
		}

		backend_info = NULL;
		ret = fi_getinfo(version, node, service,
				 flags | OFI_GETINFO_INTERNAL, new_hints,
				 &backend_info);
		fi_freeinfo(new_hints);

		if (ret == FI_SUCCESS && backend_info != NULL) {
			GPROV_LOG("Successfully resolved and locked onto "
				  "backend: %s",
				  desc->name);
			strncpy(gprov_active_backend, desc->prov_name,
				sizeof(gprov_active_backend) - 1);
			gprov_active_backend[sizeof(gprov_active_backend) - 1] =
				0;
			break;
		}

		if (backend_info) {
			fi_freeinfo(backend_info);
			backend_info = NULL;
		}

		GPROV_LOG("Backend %s unavailable, trying next...", desc->name);
	}

	if (ret != FI_SUCCESS || !backend_info)
		return ret;

	/* Core fabric.c automatically appends ;gprov */

	*info = backend_info;
	return ret;
}

struct fi_provider gprov_prov = {
	.name = "gprov",
	.version = OFI_VERSION_LATEST,
	.fi_version = OFI_VERSION_LATEST,
	.getinfo = gprov_resolve_backend,
	.fabric = gprov_fabric_open,
};

GPROV_INI
{
	GPROV_LOG("GPROV constructor initialized.");
	ofi_prov_ctx(&gprov_prov)->disable_layering = true;
	fi_param_define(&gprov_prov, "mode", FI_PARAM_INT,
			"Backend selection mode (0=verbs;ofi_rxm, 1=psm3)");
	fi_param_define(&gprov_prov, "max_qp", FI_PARAM_INT,
			"Maximum QP threshold for scale-aware provider "
			"selection (default: 800000)");
	fi_param_define(
		&gprov_prov, "arch_cores", FI_PARAM_INT,
		"Platform architectural core count ceiling (default: 192)");
	gprov_define_tuning_params();
	gprov_apply_env_tunings();
	return &gprov_prov;
}
