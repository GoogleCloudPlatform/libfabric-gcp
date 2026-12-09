dnl Copyright (c) 2026 Google LLC. All rights reserved.
dnl
dnl This software is available to you under a choice of one of two
dnl licenses: GNU General Public License (GPL) Version 2, available from
dnl the file COPYING in the main directory of this source tree, or the
dnl BSD 2-Clause license (SPDX-License-Identifier: BSD-2-Clause OR GPL-2.0-only).

AC_DEFUN([FI_GPROV_CONFIGURE], [
	gprov_happy=1
	AS_IF([test $gprov_happy -eq 1], [
		AC_DEFINE([HAVE_GPROV], [1], [Define to 1 if the gprov provider is enabled])
		$1
	], [
		$2
	])
])
