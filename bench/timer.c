/* SPDX-License-Identifier: Apache-2.0 */

/*
 * High-resolution DOS BIOS tick + PIT channel 0 timer for in-DOS benchmarks.
 * Usage: TIMER.EXE <label> <log_file> <cnt_file> <program> [args...]
 */

#include <conio.h>
#include <dos.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;

static void read_clock(u32 *out_ticks, u16 *out_pit) {
    volatile u32 __far *bios_ticks = (volatile u32 __far *)MK_FP(0x0040, 0x006C);
    u32 t1, t2;
    u8 lo, hi;

    do {
        t1 = *bios_ticks;
        outp(0x43, 0x00);
        lo = (u8)inp(0x40);
        hi = (u8)inp(0x40);
        t2 = *bios_ticks;
    } while (t1 != t2);

    *out_ticks = t1;
    *out_pit = (u16)lo | ((u16)hi << 8);
}

int main(int argc, char **argv) {
    const char *label;
    const char *log_path;
    const char *cnt_path;
    int saved_out;
    int fd;
    u32 t0, t1;
    u16 p0, p1;
    int rc;
    double s0, s1, ms;
    FILE *logf;

    if (argc < 5) {
        fprintf(stderr, "Usage: TIMER <label> <log> <cnt> <prog> [args...]\n");
        return 2;
    }

    label = argv[1];
    log_path = argv[2];
    cnt_path = argv[3];

    fflush(stdout);
    saved_out = dup(1);
    fd = open(cnt_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        fprintf(stderr, "TIMER: cannot open %s\n", cnt_path);
        return 2;
    }
    dup2(fd, 1);
    close(fd);

    read_clock(&t0, &p0);
    rc = spawnvp(P_WAIT, argv[4], (const char *const *)&argv[4]);
    read_clock(&t1, &p1);

    dup2(saved_out, 1);
    close(saved_out);

    if (t1 < t0) {
        /* Midnight rollover */
        t1 += 1573040UL;
    }
    s0 = (double)t0 * (65536.0 / 1193182.0) + (double)(65535U - p0) / 1193182.0;
    s1 = (double)t1 * (65536.0 / 1193182.0) + (double)(65535U - p1) / 1193182.0;
    if (s1 < s0) {
        s1 += 65536.0 / 1193182.0;
    }
    ms = (s1 - s0) * 1000.0;

    logf = fopen(log_path, "a");
    if (!logf) {
        fprintf(stderr, "TIMER: cannot append %s\n", log_path);
        return 2;
    }
    fprintf(logf, "%s %d %.2f\n", label, rc, ms);
    fclose(logf);
    return 0;
}
