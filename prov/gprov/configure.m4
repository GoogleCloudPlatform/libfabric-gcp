dnl Copyright (c) 2026 Google LLC. All rights reserved.
dnl
dnl This software is available to you under a choice of one of two
dnl licenses: GNU General Public License (GPL) Version 2, available from
dnl the file COPYING in the main directory of this source tree, or the
dnl BSD 2-Clause license (SPDX-License-Identifier: BSD-2-Clause OR GPL-2.0-only).

AC_DEFUN([FI_GPROV_CONFIGURE], [
	gprov_h_happy=0
	AS_IF([test x"$enable_gprov" != x"no"], [gprov_h_happy=1])
	AS_IF([test $gprov_h_happy -eq 1], [$1], [$2])
])
