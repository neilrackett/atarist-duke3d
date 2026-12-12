/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * pgo.c: linked only into a program built with PGO=gen (gcc 13), which
 * records a profile for PGO=use (tools/pgo.sh). When a timedemo ends it
 * writes the profile to PGO.DAT, before the timedemo's line goes to
 * BENCH.LOG (stdl_bench_on_finish).
 *
 * gcc's own writer can't be used: at exit it writes a file per object at
 * its path in the build (build-elf-lto-pgo/Game/src/actors.gcda), which
 * TOS's 8.3 names can't hold. So the objects are built with
 * -fprofile-info-section, and the profile is written as one stream of
 * .gcda files, which gcov-tool merge-stream turns back into files beside
 * the objects. (As TTDOOM's src/pgo.c.)
 */

#include <stdio.h>
#include <stdlib.h>
#include <gcov.h>

#include "stdl_bench.h"

/* One pointer per object in the gcov_info section, between the start and
   stop symbols the linker provides for it */
extern const struct gcov_info *const __start_gcov_info[];
extern const struct gcov_info *const __stop_gcov_info[];

static FILE *pgo_file;
static unsigned long pgo_bytes;

static void pgo_write(const void *data, unsigned n, void *arg)
{
	(void)arg;
	fwrite(data, 1, n, pgo_file);
	pgo_bytes += n;
}

static void pgo_filename(const char *name, void *arg)
{
	__gcov_filename_to_gcfn(name, pgo_write, arg);
}

static void *pgo_alloc(unsigned n, void *arg)
{
	(void)arg;
	return malloc(n);
}

static void pgo_dump(void)
{
	const struct gcov_info *const *info = __start_gcov_info;

	pgo_file = fopen("PGO.DAT", "wb");
	if (!pgo_file)
		return;
	/* Hide where info starts, or gcc may assume two different arrays'
	   addresses never meet (gcc's own example does this) */
	__asm__("" : "+r"(info));
	for (; info != __stop_gcov_info; info++)
		__gcov_info_to_gcda(*info, pgo_filename, pgo_write, pgo_alloc, NULL);
	fclose(pgo_file);
}

__attribute__((constructor)) static void pgo_init(void)
{
	stdl_bench_on_finish(pgo_dump);
}
