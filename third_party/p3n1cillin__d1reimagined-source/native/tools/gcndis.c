// SPDX-License-Identifier: GPL-2.0-or-later
// gcndis: disassemble GCN shaders from d1native frame captures.
//
//   gcndis shader.bin...            disassemble
//   gcndis <capture dir>...         every shader in <dir>/shaders
//   gcndis --census <capture dir>   which instructions the shaders use, and any that do not decode
//   gcndis --check <capture dir>    decode every shader; report unknown opcodes or bad ends
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../src/gcn.h"

typedef struct { char name[64]; int enc; unsigned op; unsigned uses, shaders; } Count;
static Count counts[4096];
static int ncounts;
static int mode; // 0 disasm, 1 census, 2 check
static int problems, nshaders;

static Count* count_of(int enc, unsigned op) {
    for (int i = 0; i < ncounts; i++)
        if (counts[i].enc == enc && counts[i].op == op) return &counts[i];
    Count* c = &counts[ncounts++];
    c->enc = enc; c->op = op;
    const char* n = gcn_op_name(enc, op);
    if (n) snprintf(c->name, sizeof c->name, "%s", n);
    else snprintf(c->name, sizeof c->name, "%s_op%u ?", gcn_enc_name(enc), op);
    return c;
}

static void shader(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) { perror(path); return; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    uint32_t* code = calloc(1, size + 8);
    if (fread(code, 1, size, f) != (size_t)size) { fclose(f); free(code); return; }
    fclose(f);
    nshaders++;
    size_t n = size / 4, i = 0;
    int ended = 0;
    static unsigned char seen[4096];
    memset(seen, 0, sizeof seen);
    if (mode == 0) printf("; %s (%ld bytes)\n", path, size);
    while (i < n) {
        GcnInst in;
        int bad = gcn_decode(code + i, n - i, &in);
        if (mode == 0) {
            char text[256];
            printf("  %04zx: %08x", i * 4, code[i]);
            if (in.dwords >= 2) printf(" %08x", code[i + 1]); else printf("         ");
            if (in.dwords >= 3) printf(" %08x", code[i + 2]); else printf("         ");
            printf("  %s\n", bad ? "<undecodable>" : gcn_disasm(&in, (uint32_t)(i * 4), text, sizeof text));
        } else {
            Count* c = count_of(in.enc, in.op);
            int k = (int)(c - counts);
            c->uses++;
            if (!seen[k]) { seen[k] = 1; c->shaders++; }
            if ((bad || !gcn_op_name(in.enc, in.op)) && mode == 2) {
                printf("%s: +0x%zx: unknown %s op %u (%08x)\n", path, i * 4, gcn_enc_name(in.enc), in.op, code[i]);
                problems++;
            }
        }
        if (bad) break;
        i += in.dwords;
        if (gcn_is_end(&in)) { ended = 1; break; }
    }
    if (mode == 2) {
        size_t rest = (n - i) * 4;
        // after the code: nothing, or Sony's 0x40-byte "OrbShdr" block (possibly after padding)
        int ok = ended && (rest == 0 || (rest >= 0x40 && !memcmp((char*)code + size - 0x40, "OrbShdr", 7)));
        if (!ok) {
            printf("%s: %s, %zu bytes after the end\n", path, ended ? "ended" : "did not end", rest);
            problems++;
        }
    }
    if (mode == 0) printf("\n");
    free(code);
}

static void arg(const char* p) {
    struct stat st;
    if (stat(p, &st)) { perror(p); return; }
    if (!S_ISDIR(st.st_mode)) { shader(p); return; }
    char dir[1024];
    snprintf(dir, sizeof dir, "%s/shaders", p);
    DIR* d = opendir(dir);
    if (!d) { snprintf(dir, sizeof dir, "%s", p); d = opendir(dir); }
    if (!d) { perror(p); return; }
    struct dirent* e;
    char** names = NULL;
    int nn = 0;
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l > 4 && !strcmp(e->d_name + l - 4, ".bin")) {
            names = realloc(names, sizeof *names * (nn + 1));
            names[nn++] = strdup(e->d_name);
        }
    }
    closedir(d);
    int cmp(const void* a, const void* b) { return strcmp(*(char**)a, *(char**)b); }
    qsort(names, nn, sizeof *names, cmp);
    for (int i = 0; i < nn; i++) {
        char path[2048];
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        shader(path);
        free(names[i]);
    }
    free(names);
}

static int by_enc(const void* a, const void* b) {
    const Count *x = a, *y = b;
    return x->enc != y->enc ? x->enc - y->enc : (int)x->op - (int)y->op;
}

int main(int argc, char** argv) {
    int first = 1;
    if (argc > 1 && !strcmp(argv[1], "--census")) { mode = 1; first = 2; }
    if (argc > 1 && !strcmp(argv[1], "--check")) { mode = 2; first = 2; }
    if (first >= argc) {
        fprintf(stderr, "usage: gcndis [--census|--check] <shader.bin | capture dir>...\n");
        return 1;
    }
    for (int i = first; i < argc; i++) arg(argv[i]);
    if (mode == 1) {
        qsort(counts, ncounts, sizeof *counts, by_enc);
        unsigned total = 0;
        for (int i = 0; i < ncounts; i++) total += counts[i].uses;
        printf("%d shaders, %u instructions, %d distinct\n", nshaders, total, ncounts);
        for (int i = 0; i < ncounts; i++)
            printf("  %-6s %-28s %6u uses in %4u shaders\n", gcn_enc_name(counts[i].enc), counts[i].name,
                   counts[i].uses, counts[i].shaders);
    }
    if (mode == 2) printf("%d shaders checked, %d problems\n", nshaders, problems);
    return problems ? 2 : 0;
}
