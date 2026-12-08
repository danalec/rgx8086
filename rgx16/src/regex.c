/* SPDX-License-Identifier: Apache-2.0 */

#include "regex.h"
#include <stdio.h>
#include <string.h>

static u8 fold_lower(u8 c) {
    if (c >= 'A' && c <= 'Z') {
        return (u8)(c + ('a' - 'A'));
    }
    return c;
}

static int is_word_byte(u8 c) {
    return (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') ||
           c == '_';
}

static void cls_set(RgxClass *cls, u8 c) {
    cls->bits[c >> 3] |= (u8)(1U << (c & 7));
}

static int cls_test(const RgxClass *cls, u8 c) {
    return (cls->bits[c >> 3] & (u8)(1U << (c & 7))) != 0;
}

static void cls_set_icase(RgxClass *cls, u8 c, int icase) {
    cls_set(cls, c);
    if (icase) {
        if (c >= 'A' && c <= 'Z') {
            cls_set(cls, (u8)(c + ('a' - 'A')));
        } else if (c >= 'a' && c <= 'z') {
            cls_set(cls, (u8)(c - ('a' - 'A')));
        }
    }
}

static void cls_add_escape(RgxClass *cls, u8 esc, int icase) {
    u16 i;
    switch (esc) {
    case 'd':
        for (i = '0'; i <= '9'; i++) cls_set(cls, (u8)i);
        break;
    case 'D':
        for (i = 0; i < 256; i++) {
            if (i < '0' || i > '9') cls_set(cls, (u8)i);
        }
        break;
    case 'w':
        for (i = 0; i < 256; i++) {
            if (is_word_byte((u8)i)) cls_set(cls, (u8)i);
        }
        break;
    case 'W':
        for (i = 0; i < 256; i++) {
            if (!is_word_byte((u8)i)) cls_set(cls, (u8)i);
        }
        break;
    case 's':
        cls_set(cls, ' ');
        cls_set(cls, '\t');
        cls_set(cls, '\r');
        cls_set(cls, '\n');
        cls_set(cls, '\f');
        cls_set(cls, '\v');
        break;
    case 'S':
        for (i = 0; i < 256; i++) {
            if (i != ' ' && i != '\t' && i != '\r' &&
                i != '\n' && i != '\f' && i != '\v') {
                cls_set(cls, (u8)i);
            }
        }
        break;
    case 't':
        cls_set(cls, '\t');
        break;
    case 'n':
        cls_set(cls, '\n');
        break;
    case 'r':
        cls_set(cls, '\r');
        break;
    default:
        cls_set_icase(cls, esc, icase);
        break;
    }
}

/* --- Recursive-descent Thompson NFA compiler --- */

typedef struct {
    u16 start;
    /* Linked list of dangling jump targets encoded in inst[].out/out1?
       Keep it simple: track patchable slots in a small list per fragment. */
    u16 out_list[32];
    u16 nout;
} Frag;

/* To avoid large Frag structs on the 16-bit stack, keep a static pool
   of patch lists or operate on instruction indices directly.
   Even simpler: an explicit patch array on the static compiler struct. */
#define MAX_PATCHES 512

typedef struct {
    RgxRegex *re;
    const char *p;
    int icase;
    char *err;
    u16 errcap;
    int failed;
    u16 patch_inst[MAX_PATCHES];
    u8  patch_field[MAX_PATCHES]; /* 0 = out, 1 = out1 */
    u16 patch_next[MAX_PATCHES];
    u16 npatch;
} Compiler;

typedef struct {
    u16 start;
    u16 patch_head; /* index into Compiler patch_* or 0xFFFF */
} NfaFrag;

static void set_err(Compiler *c, const char *msg) {
    u16 n;
    if (c->failed) return;
    c->failed = 1;
    if (c->err && c->errcap > 0) {
        n = (u16)strlen(msg);
        if (n >= c->errcap) n = (u16)(c->errcap - 1);
        memcpy(c->err, msg, n);
        c->err[n] = '\0';
    }
}

static u16 emit_inst(Compiler *c, u8 op, u8 ch, u16 out, u16 out1) {
    u16 idx;
    if (c->re->ninst >= RGX_MAX_PROG) {
        set_err(c, "regex program too large");
        return 0;
    }
    idx = c->re->ninst++;
    c->re->prog[idx].op = op;
    c->re->prog[idx].ch = ch;
    c->re->prog[idx].out = out;
    c->re->prog[idx].out1 = out1;
    return idx;
}

static u16 new_patch(Compiler *c, u16 inst_idx, u8 field) {
    u16 id;
    if (c->npatch >= MAX_PATCHES) {
        set_err(c, "regex patch table overflow");
        return 0xFFFFU;
    }
    id = c->npatch++;
    c->patch_inst[id] = inst_idx;
    c->patch_field[id] = field;
    c->patch_next[id] = 0xFFFFU;
    return id;
}

static u16 append_patch(Compiler *c, u16 a, u16 b) {
    u16 cur;
    if (a == 0xFFFFU) return b;
    if (b == 0xFFFFU) return a;
    cur = a;
    while (c->patch_next[cur] != 0xFFFFU) {
        cur = c->patch_next[cur];
    }
    c->patch_next[cur] = b;
    return a;
}

static void patch_list(Compiler *c, u16 head, u16 target) {
    u16 cur = head;
    while (cur != 0xFFFFU) {
        u16 inst_idx = c->patch_inst[cur];
        if (c->patch_field[cur] == 0) {
            c->re->prog[inst_idx].out = target;
        } else {
            c->re->prog[inst_idx].out1 = target;
        }
        cur = c->patch_next[cur];
    }
}

static NfaFrag parse_alt(Compiler *c, int depth);

static NfaFrag make_empty_frag(Compiler *c) {
    u16 s = emit_inst(c, OP_JMP, 0, 0xFFFFU, 0xFFFFU);
    NfaFrag f;
    f.start = s;
    f.patch_head = new_patch(c, s, 0);
    return f;
}

static NfaFrag parse_class(Compiler *c) {
    u16 cls_idx;
    RgxClass *cls;
    int neg = 0;
    int first = 1;
    u8 op;
    u16 s;
    NfaFrag f;

    c->p++; /* consume '[' */
    if (c->re->nclass >= RGX_MAX_CCLASS) {
        set_err(c, "too many character classes");
        f.start = 0; f.patch_head = 0xFFFFU;
        return f;
    }
    cls_idx = c->re->nclass++;
    cls = &c->re->classes[cls_idx];
    memset(cls, 0, sizeof(*cls));

    if (*c->p == '^') {
        neg = 1;
        c->p++;
    }

    while (*c->p != '\0') {
        u8 ch;
        if (*c->p == ']' && !first) {
            c->p++;
            op = neg ? (u8)OP_NCLASS : (u8)OP_CLASS;
            s = emit_inst(c, op, (u8)cls_idx, 0xFFFFU, 0xFFFFU);
            f.start = s;
            f.patch_head = new_patch(c, s, 0);
            return f;
        }
        first = 0;
        if (*c->p == '\\') {
            c->p++;
            if (*c->p == '\0') {
                set_err(c, "trailing backslash in class");
                f.start = 0; f.patch_head = 0xFFFFU;
                return f;
            }
            ch = (u8)*c->p++;
            if (ch == 'd' || ch == 'D' || ch == 'w' || ch == 'W' ||
                ch == 's' || ch == 'S' || ch == 't' || ch == 'n' || ch == 'r') {
                cls_add_escape(cls, ch, c->icase);
                continue;
            }
        } else {
            ch = (u8)*c->p++;
        }

        if (c->p[0] == '-' && c->p[1] != ']' && c->p[1] != '\0') {
            u8 hi;
            u16 k;
            c->p++; /* consume '-' */
            if (*c->p == '\\') {
                c->p++;
                if (*c->p == '\0') {
                    set_err(c, "trailing backslash in range");
                    f.start = 0; f.patch_head = 0xFFFFU;
                    return f;
                }
            }
            hi = (u8)*c->p++;
            if (hi < ch) {
                set_err(c, "invalid character range");
                f.start = 0; f.patch_head = 0xFFFFU;
                return f;
            }
            for (k = ch; k <= hi; k++) {
                cls_set_icase(cls, (u8)k, c->icase);
            }
        } else {
            cls_set_icase(cls, ch, c->icase);
        }
    }

    set_err(c, "unclosed character class");
    f.start = 0;
    f.patch_head = 0xFFFFU;
    return f;
}

static NfaFrag parse_atom(Compiler *c, int depth) {
    NfaFrag f;
    u16 s;
    u8 ch;

    f.start = 0;
    f.patch_head = 0xFFFFU;
    if (c->failed) return f;

    ch = (u8)*c->p;
    if (ch == '(') {
        if (depth >= 16) {
            set_err(c, "parentheses nested too deeply");
            return f;
        }
        c->p++;
        /* Support non-capturing (?:...) prefix if encountered */
        if (c->p[0] == '?' && c->p[1] == ':') {
            c->p += 2;
        }
        f = parse_alt(c, depth + 1);
        if (c->failed) return f;
        if (*c->p != ')') {
            set_err(c, "unclosed group");
            return f;
        }
        c->p++;
        return f;
    }
    if (ch == '[') {
        return parse_class(c);
    }
    if (ch == '.') {
        c->p++;
        s = emit_inst(c, OP_ANY, 0, 0xFFFFU, 0xFFFFU);
        f.start = s;
        f.patch_head = new_patch(c, s, 0);
        return f;
    }
    if (ch == '^') {
        c->p++;
        s = emit_inst(c, OP_BOL, 0, 0xFFFFU, 0xFFFFU);
        f.start = s;
        f.patch_head = new_patch(c, s, 0);
        return f;
    }
    if (ch == '$') {
        c->p++;
        s = emit_inst(c, OP_EOL, 0, 0xFFFFU, 0xFFFFU);
        f.start = s;
        f.patch_head = new_patch(c, s, 0);
        return f;
    }
    if (ch == '*' || ch == '+' || ch == '?') {
        set_err(c, "nothing to repeat");
        return f;
    }
    if (ch == '\\') {
        c->p++;
        if (*c->p == '\0') {
            set_err(c, "trailing backslash");
            return f;
        }
        ch = (u8)*c->p++;
        if (ch == 'd' || ch == 'D' || ch == 'w' || ch == 'W' ||
            ch == 's' || ch == 'S') {
            u16 cls_idx;
            if (c->re->nclass >= RGX_MAX_CCLASS) {
                set_err(c, "too many character classes");
                return f;
            }
            cls_idx = c->re->nclass++;
            memset(&c->re->classes[cls_idx], 0, sizeof(RgxClass));
            cls_add_escape(&c->re->classes[cls_idx], ch, c->icase);
            s = emit_inst(c, OP_CLASS, (u8)cls_idx, 0xFFFFU, 0xFFFFU);
            f.start = s;
            f.patch_head = new_patch(c, s, 0);
            return f;
        }
        if (ch == 't') ch = '\t';
        else if (ch == 'n') ch = '\n';
        else if (ch == 'r') ch = '\r';
        s = emit_inst(c, OP_LIT, c->icase ? fold_lower(ch) : ch, 0xFFFFU, 0xFFFFU);
        f.start = s;
        f.patch_head = new_patch(c, s, 0);
        return f;
    }

    c->p++;
    s = emit_inst(c, OP_LIT, c->icase ? fold_lower(ch) : ch, 0xFFFFU, 0xFFFFU);
    f.start = s;
    f.patch_head = new_patch(c, s, 0);
    return f;
}

static NfaFrag parse_piece(Compiler *c, int depth) {
    NfaFrag atom = parse_atom(c, depth);
    char q;
    u16 s;
    NfaFrag out;

    if (c->failed) return atom;

    while (*c->p == '*' || *c->p == '+' || *c->p == '?') {
        q = *c->p++;
        /* Ignore optional non-greedy '?' modifier (search only asks match/no-match) */
        if (*c->p == '?') {
            c->p++;
        }
        if (q == '?') {
            s = emit_inst(c, OP_SPLIT, 0, atom.start, 0xFFFFU);
            out.start = s;
            out.patch_head = append_patch(c, atom.patch_head, new_patch(c, s, 1));
            atom = out;
        } else if (q == '*') {
            s = emit_inst(c, OP_SPLIT, 0, atom.start, 0xFFFFU);
            patch_list(c, atom.patch_head, s);
            out.start = s;
            out.patch_head = new_patch(c, s, 1);
            atom = out;
        } else { /* '+' */
            s = emit_inst(c, OP_SPLIT, 0, atom.start, 0xFFFFU);
            patch_list(c, atom.patch_head, s);
            out.start = atom.start;
            out.patch_head = new_patch(c, s, 1);
            atom = out;
        }
        if (c->failed) break;
    }
    return atom;
}

static NfaFrag parse_concat(Compiler *c, int depth) {
    NfaFrag seq;
    int has_seq = 0;

    seq.start = 0;
    seq.patch_head = 0xFFFFU;

    while (*c->p != '\0' && *c->p != '|' && *c->p != ')') {
        NfaFrag p = parse_piece(c, depth);
        if (c->failed) return seq;
        if (!has_seq) {
            seq = p;
            has_seq = 1;
        } else {
            patch_list(c, seq.patch_head, p.start);
            seq.patch_head = p.patch_head;
        }
    }

    if (!has_seq) {
        return make_empty_frag(c);
    }
    return seq;
}

static NfaFrag parse_alt(Compiler *c, int depth) {
    NfaFrag lhs = parse_concat(c, depth);
    if (c->failed) return lhs;

    while (*c->p == '|') {
        NfaFrag rhs;
        u16 s;
        c->p++;
        rhs = parse_concat(c, depth);
        if (c->failed) return lhs;
        s = emit_inst(c, OP_SPLIT, 0, lhs.start, rhs.start);
        lhs.start = s;
        lhs.patch_head = append_patch(c, lhs.patch_head, rhs.patch_head);
    }
    return lhs;
}

int regex_compile(RgxRegex *re, const char *pat, int fixed, int icase, int word,
                  char *errbuf, u16 errcap) {
    static Compiler comp;
    NfaFrag root;
    u16 match_pc;

    memset(re, 0, sizeof(*re));
    re->fixed = fixed;
    re->icase = icase;
    re->word = word;

    if (fixed) {
        re->fixed_pat = pat;
        re->fixed_len = (u16)strlen(pat);
        return 0;
    }

    memset(&comp, 0, sizeof(comp));
    comp.re = re;
    comp.p = pat;
    comp.icase = icase;
    comp.err = errbuf;
    comp.errcap = errcap;

    root = parse_alt(&comp, 0);
    if (comp.failed) {
        return -1;
    }
    if (*comp.p == ')') {
        set_err(&comp, "unmatched closing parenthesis");
        return -1;
    }
    if (*comp.p != '\0') {
        set_err(&comp, "unexpected trailing character");
        return -1;
    }

    match_pc = emit_inst(&comp, OP_MATCH, 0, 0xFFFFU, 0xFFFFU);
    if (comp.failed) return -1;
    patch_list(&comp, root.patch_head, match_pc);
    re->start = root.start;
    return 0;
}

/* --- Literal fast-path --- */

static int search_fixed_at(const RgxRegex *re, const char *line, u16 len, u16 start) {
    u16 plen = re->fixed_len;
    u16 i, j;

    if (plen == 0) {
        return 1;
    }
    if (len < plen || start > (u16)(len - plen)) {
        return 0;
    }

    for (i = start; i <= (u16)(len - plen); i++) {
        if (re->word) {
            if (i > 0 && is_word_byte((u8)line[i - 1])) continue;
            if ((u16)(i + plen) < len && is_word_byte((u8)line[i + plen])) continue;
        }
        for (j = 0; j < plen; j++) {
            u8 a = (u8)line[i + j];
            u8 b = (u8)re->fixed_pat[j];
            if (re->icase) {
                if (fold_lower(a) != fold_lower(b)) break;
            } else {
                if (a != b) break;
            }
        }
        if (j == plen) {
            return 1;
        }
    }
    return 0;
}

/* --- Thompson NFA simulation --- */

typedef struct {
    u16 words[RGX_STATE_WORDS];
} StateSet;

static void set_clear(StateSet *s) {
    memset(s->words, 0, sizeof(s->words));
}

static int set_has(const StateSet *s, u16 pc) {
    return (s->words[pc >> 4] & (u16)(1U << (pc & 15))) != 0;
}

static void add_state(const RgxRegex *re, StateSet *s, u16 pc,
                      u16 pos, u16 len) {
    /* Iterative epsilon-closure using a small fixed stack */
    u16 stk[64];
    u16 sp = 0;

    stk[sp++] = pc;
    while (sp > 0) {
        u16 cur = stk[--sp];
        const RgxInst *ins;
        if (cur == 0xFFFFU || cur >= re->ninst) continue;
        if (set_has(s, cur)) continue;
        s->words[cur >> 4] |= (u16)(1U << (cur & 15));

        ins = &re->prog[cur];
        switch (ins->op) {
        case OP_JMP:
            if (sp < 64) stk[sp++] = ins->out;
            break;
        case OP_SPLIT:
            if (sp < 63) {
                stk[sp++] = ins->out1;
                stk[sp++] = ins->out;
            }
            break;
        case OP_BOL:
            if (pos == 0 && sp < 64) stk[sp++] = ins->out;
            break;
        case OP_EOL:
            if (pos == len && sp < 64) stk[sp++] = ins->out;
            break;
        default:
            break;
        }
    }
}

static int nfa_match_at(const RgxRegex *re, const char *line, u16 len, u16 start) {
    static StateSet cur;
    static StateSet nxt;
    u16 pos;
    u16 w, b;

    if (re->word && start > 0 && is_word_byte((u8)line[start - 1])) {
        return 0;
    }

    set_clear(&cur);
    add_state(re, &cur, re->start, start, len);

    for (pos = start; pos <= len; pos++) {
        /* Check if any active state is OP_MATCH */
        for (w = 0; w < RGX_STATE_WORDS; w++) {
            u16 bits = cur.words[w];
            if (!bits) continue;
            for (b = 0; b < 16; b++) {
                if (bits & (u16)(1U << b)) {
                    u16 pc = (u16)((w << 4) | b);
                    if (pc < re->ninst && re->prog[pc].op == OP_MATCH) {
                        if (!re->word || pos == len || !is_word_byte((u8)line[pos])) {
                            return 1;
                        }
                    }
                }
            }
        }

        if (pos == len) break;

        set_clear(&nxt);
        {
            u8 ch = (u8)line[pos];
            u8 fch = re->icase ? fold_lower(ch) : ch;
            int any_next = 0;

            for (w = 0; w < RGX_STATE_WORDS; w++) {
                u16 bits = cur.words[w];
                if (!bits) continue;
                for (b = 0; b < 16; b++) {
                    if (bits & (u16)(1U << b)) {
                        u16 pc = (u16)((w << 4) | b);
                        const RgxInst *ins = &re->prog[pc];
                        int ok = 0;
                        switch (ins->op) {
                        case OP_LIT:
                            ok = (fch == ins->ch);
                            break;
                        case OP_ANY:
                            ok = (ch != '\n');
                            break;
                        case OP_CLASS:
                            ok = cls_test(&re->classes[ins->ch], ch);
                            break;
                        case OP_NCLASS:
                            ok = !cls_test(&re->classes[ins->ch], ch);
                            break;
                        default:
                            break;
                        }
                        if (ok) {
                            add_state(re, &nxt, ins->out, (u16)(pos + 1), len);
                            any_next = 1;
                        }
                    }
                }
            }
            if (!any_next) {
                /* Still need to check if nxt received OP_MATCH? No, if !any_next nxt is empty. */
                return 0;
            }
        }
        cur = nxt;
    }

    return 0;
}

static int nfa_search_single_pass(const RgxRegex *re, const char *line, u16 len) {
    static StateSet cur;
    static StateSet nxt;
    u16 pos;
    u16 w, b;

    set_clear(&cur);
    add_state(re, &cur, re->start, 0, len);

    for (pos = 0; pos <= len; pos++) {
        for (w = 0; w < RGX_STATE_WORDS; w++) {
            u16 bits = cur.words[w];
            if (!bits) continue;
            for (b = 0; b < 16; b++) {
                if (bits & (u16)(1U << b)) {
                    u16 pc = (u16)((w << 4) | b);
                    if (pc < re->ninst && re->prog[pc].op == OP_MATCH) {
                        return 1;
                    }
                }
            }
        }

        if (pos == len) break;

        set_clear(&nxt);
        {
            u8 ch = (u8)line[pos];
            u8 fch = re->icase ? fold_lower(ch) : ch;

            for (w = 0; w < RGX_STATE_WORDS; w++) {
                u16 bits = cur.words[w];
                if (!bits) continue;
                for (b = 0; b < 16; b++) {
                    if (bits & (u16)(1U << b)) {
                        u16 pc = (u16)((w << 4) | b);
                        const RgxInst *ins = &re->prog[pc];
                        int ok = 0;
                        switch (ins->op) {
                        case OP_LIT:
                            ok = (fch == ins->ch);
                            break;
                        case OP_ANY:
                            ok = (ch != '\n');
                            break;
                        case OP_CLASS:
                            ok = cls_test(&re->classes[ins->ch], ch);
                            break;
                        case OP_NCLASS:
                            ok = !cls_test(&re->classes[ins->ch], ch);
                            break;
                        default:
                            break;
                        }
                        if (ok) {
                            add_state(re, &nxt, ins->out, (u16)(pos + 1), len);
                        }
                    }
                }
            }
        }
        add_state(re, &nxt, re->start, (u16)(pos + 1), len);
        cur = nxt;
    }
    return 0;
}

int regex_search_line(const RgxRegex *re, const char *line, u16 len) {
    u16 start;

    if (re->fixed) {
        return search_fixed_at(re, line, len, 0);
    }

    if (!re->word) {
        return nfa_search_single_pass(re, line, len);
    }

    for (start = 0; start <= len; start++) {
        if (nfa_match_at(re, line, len, start)) {
            return 1;
        }
    }
    return 0;
}
