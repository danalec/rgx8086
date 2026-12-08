/* SPDX-License-Identifier: Apache-2.0 */

#include "adapters.h"
#include "adp_com.h"
#include <string.h>

#if !defined(RGX_FLAVOR_MIN) && !defined(RGX_FLAVOR_DOC) && \
    !defined(RGX_FLAVOR_TAB) && !defined(RGX_FLAVOR_ARC) && \
    !defined(RGX_FLAVOR_BBS) && !defined(RGX_FLAVOR_SYS)
#define RGX_FLAVOR_CLASSIC 1
#endif

#if defined(RGX_FLAVOR_CLASSIC) || defined(RGX_FLAVOR_ARC)
#include "adp_zip.h"
#endif

#if defined(RGX_FLAVOR_CLASSIC) || defined(RGX_FLAVOR_DOC) || defined(RGX_FLAVOR_BBS)
#include "adp_doc.h"
#endif

#if defined(RGX_FLAVOR_CLASSIC) || defined(RGX_FLAVOR_TAB)
#include "adp_tab.h"
#endif

#if defined(RGX_FLAVOR_ARC)
#include "adp_arc.h"
#endif

#if defined(RGX_FLAVOR_BBS)
#include "adp_bbs.h"
#endif

#if defined(RGX_FLAVOR_SYS)
#include "adp_sys.h"
#endif

int search_file(const RgxOpts *opts, const RgxRegex *re, const char *path) {
    FILE *fp;
    int res;
#if !defined(RGX_FLAVOR_MIN)
    u8 head[8];
    size_t hgot;
#endif

    fp = fopen(path, "rb");
    if (!fp) {
        return -1;
    }

#if !defined(RGX_FLAVOR_MIN)
    if (!opts->no_adapters) {
        memset(head, 0, sizeof(head));
        hgot = fread(head, 1, sizeof(head), fp);

#if defined(RGX_FLAVOR_CLASSIC) || defined(RGX_FLAVOR_ARC)
        if (has_ext(path, ".ZIP") ||
            (hgot >= 4 && head[0] == 0x50U && head[1] == 0x4BU &&
             head[2] == 0x03U && head[3] == 0x04U)) {
            res = search_zip(fp, opts, re, path);
            fclose(fp);
            return res;
        }
#endif

#if defined(RGX_FLAVOR_CLASSIC) || defined(RGX_FLAVOR_DOC)
        if (has_ext(path, ".RTF") ||
            (hgot >= 5 && memcmp(head, "{\\rtf", 5) == 0)) {
            res = search_rtf(fp, opts, re, path);
            fclose(fp);
            return res;
        }

        if (has_ext(path, ".WS") || has_ext(path, ".WS3") || has_ext(path, ".WS4")) {
            res = search_wordstar(fp, opts, re, path);
            fclose(fp);
            return res;
        }

        if (has_ext(path, ".WPD") || has_ext(path, ".WP") ||
            has_ext(path, ".WP5") || has_ext(path, ".WP6") ||
            (hgot >= 4 && head[0] == 0xFFU && head[1] == 'W' &&
             head[2] == 'P' && head[3] == 'C')) {
            res = search_wordperfect(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }
#endif

#if defined(RGX_FLAVOR_DOC)
        if (has_ext(path, ".DOC") ||
            (hgot >= 4 && head[0] == 0x31U && head[1] == 0xBEU &&
             head[2] == 0x00U && head[3] == 0x00U)) {
            res = search_msword_dos(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".NG") ||
            (hgot >= 2 && head[0] == 'N' && head[1] == 'G')) {
            res = search_norton_guide(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }
#endif

#if defined(RGX_FLAVOR_DOC) || defined(RGX_FLAVOR_BBS)
        if (has_ext(path, ".ANS") || has_ext(path, ".NFO") || has_ext(path, ".DIZ")) {
            res = search_ansi(fp, opts, re, path);
            fclose(fp);
            return res;
        }
#endif

#if defined(RGX_FLAVOR_CLASSIC) || defined(RGX_FLAVOR_TAB)
        if (has_ext(path, ".DBF") && hgot >= 1 && is_dbf_version(head[0])) {
            res = search_dbf(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".WK1") || has_ext(path, ".WKS") || has_ext(path, ".WK3") ||
#if defined(RGX_FLAVOR_TAB)
            has_ext(path, ".WQ1") || has_ext(path, ".WB1") ||
#endif
            (hgot >= 6 && head[0] == 0x00U && head[1] == 0x00U &&
             head[2] == 0x02U && head[3] == 0x00U &&
             (head[4] == 0x04U || head[4] == 0x05U || head[4] == 0x06U) &&
             head[5] == 0x04U)) {
            res = search_lotus(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }
#endif

#if defined(RGX_FLAVOR_TAB)
        if (has_ext(path, ".SLK") ||
            (hgot >= 3 && memcmp(head, "ID;", 3) == 0)) {
            res = search_sylk(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".DIF") ||
            (hgot >= 5 && memcmp(head, "TABLE", 5) == 0)) {
            res = search_dif(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".DBT")) {
            res = search_dbt(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".FPT")) {
            res = search_fpt(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }
#endif

#if defined(RGX_FLAVOR_ARC)
        if (has_ext(path, ".ARJ") ||
            (hgot >= 2 && head[0] == 0x60U && head[1] == 0xEAU)) {
            res = search_arj(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".LZH") || has_ext(path, ".LHA") ||
            (hgot >= 7 && head[2] == '-' && head[3] == 'l' &&
             (head[4] == 'h' || head[4] == 'z') && head[6] == '-')) {
            res = search_lzh(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".ARC") ||
            (hgot >= 2 && head[0] == 0x1AU && head[1] >= 1U && head[1] <= 9U)) {
            res = search_arc(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".ZOO") ||
            (hgot >= 4 && memcmp(head, "ZOO ", 4) == 0)) {
            res = search_zoo(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".CAB") ||
            (hgot >= 4 && memcmp(head, "MSCF", 4) == 0)) {
            res = search_cab(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }
#endif

#if defined(RGX_FLAVOR_BBS)
        if (has_ext(path, ".QWK") && hgot >= 4 &&
            head[0] == 0x50U && head[1] == 0x4BU && head[2] == 0x03U && head[3] == 0x04U) {
            res = search_qwk_zip(fp, opts, re, path);
            fclose(fp);
            return res;
        }

        if (has_basename(path, "MESSAGES.DAT") ||
            (has_ext(path, ".DAT") && hgot >= 8 && memcmp(head, "Produced", 8) == 0)) {
            res = search_qwk_dat(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".PKT")) {
            res = search_fidonet_pkt(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".MSG")) {
            res = search_fidonet_msg(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".MBX")) {
            res = search_mbx(fp, opts, re, path);
            fclose(fp);
            return res;
        }
#endif

#if defined(RGX_FLAVOR_SYS)
        if (has_ext(path, ".IMG") || has_ext(path, ".IMA") || has_ext(path, ".VFD")) {
            res = search_fat_img(fp, opts, re, path);
            if (res != -2) {
                fclose(fp);
                return res;
            }
            fseek(fp, 0L, SEEK_SET);
        }

        if (has_ext(path, ".EXE") || has_ext(path, ".DLL") || has_ext(path, ".COM")) {
            res = search_exe_bin(fp, opts, re, path);
            fclose(fp);
            return res;
        }
#endif
    }
#endif /* !RGX_FLAVOR_MIN */

    res = search_plain(fp, opts, re, path);
    fclose(fp);
    return res;
}
