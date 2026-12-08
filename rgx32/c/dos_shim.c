/* SPDX-License-Identifier: Apache-2.0 */

#include <direct.h>
#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int rgx32_main(int argc, const char *const *argv);
#pragma aux rgx32_main "rgx32_main" parm caller [] value [eax] modify [eax ecx edx];

void *dos_malloc(unsigned int size);
void dos_free(void *ptr);
void *dos_realloc(void *ptr, unsigned int size);
void dos_write_stdout(const void *buf, unsigned int len);
void dos_write_stderr(const void *buf, unsigned int len);
void dos_flush_stdout(void);
void dos_exit(int code);
void *dos_fopen_rb(const char *path);
void *dos_fopen_wb(const char *path);
unsigned int dos_fread(void *buf, unsigned int len, void *fp);
unsigned int dos_fwrite(const void *buf, unsigned int len, void *fp);
int dos_fseek(void *fp, long offset, int whence);
long dos_ftell(void *fp);
void dos_fclose(void *fp);
int dos_mkdir(const char *path);
unsigned int dos_find_struct_size(void);
int dos_findfirst(const char *pattern, unsigned int attr, void *out_find_t);
int dos_findnext(void *find_t);
int dos_find_info(const void *find_t, unsigned int *out_attrib,
                  char *out_name, unsigned int cap);

#pragma aux dos_malloc "dos_malloc" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_free "dos_free" parm caller [] modify [eax ecx edx];
#pragma aux dos_realloc "dos_realloc" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_write_stdout "dos_write_stdout" parm caller [] modify [eax ecx edx];
#pragma aux dos_write_stderr "dos_write_stderr" parm caller [] modify [eax ecx edx];
#pragma aux dos_flush_stdout "dos_flush_stdout" parm caller [] modify [eax ecx edx];
#pragma aux dos_exit "dos_exit" parm caller [] modify [eax ecx edx];
#pragma aux dos_fopen_rb "dos_fopen_rb" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_fopen_wb "dos_fopen_wb" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_fread "dos_fread" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_fwrite "dos_fwrite" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_fseek "dos_fseek" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_ftell "dos_ftell" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_fclose "dos_fclose" parm caller [] modify [eax ecx edx];
#pragma aux dos_mkdir "dos_mkdir" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_find_struct_size "dos_find_struct_size" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_findfirst "dos_findfirst" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_findnext "dos_findnext" parm caller [] value [eax] modify [eax ecx edx];
#pragma aux dos_find_info "dos_find_info" parm caller [] value [eax] modify [eax ecx edx];

void *dos_malloc(unsigned int size) {
    return malloc(size);
}

void dos_free(void *ptr) {
    free(ptr);
}

void *dos_realloc(void *ptr, unsigned int size) {
    return realloc(ptr, size);
}

void dos_write_stdout(const void *buf, unsigned int len) {
    if (len > 0U) {
        fwrite(buf, 1, len, stdout);
    }
}

void dos_write_stderr(const void *buf, unsigned int len) {
    if (len > 0U) {
        fwrite(buf, 1, len, stderr);
    }
}

void dos_flush_stdout(void) {
    fflush(stdout);
}

void dos_exit(int code) {
    fflush(stdout);
    fflush(stderr);
    exit(code);
}

void *dos_fopen_rb(const char *path) {
    return (void *)fopen(path, "rb");
}

void *dos_fopen_wb(const char *path) {
    return (void *)fopen(path, "wb");
}

unsigned int dos_fread(void *buf, unsigned int len, void *fp) {
    return (unsigned int)fread(buf, 1, len, (FILE *)fp);
}

unsigned int dos_fwrite(const void *buf, unsigned int len, void *fp) {
    return (unsigned int)fwrite(buf, 1, len, (FILE *)fp);
}

int dos_mkdir(const char *path) {
    return mkdir(path);
}

int dos_fseek(void *fp, long offset, int whence) {
    return fseek((FILE *)fp, offset, whence);
}

long dos_ftell(void *fp) {
    return ftell((FILE *)fp);
}

void dos_fclose(void *fp) {
    if (fp != NULL) {
        fclose((FILE *)fp);
    }
}

unsigned int dos_find_struct_size(void) {
    return (unsigned int)sizeof(struct find_t);
}

int dos_findfirst(const char *pattern, unsigned int attr, void *out_find_t) {
    return (int)_dos_findfirst(pattern, attr, (struct find_t *)out_find_t);
}

int dos_findnext(void *find_t) {
    return (int)_dos_findnext((struct find_t *)find_t);
}

int dos_find_info(const void *find_t, unsigned int *out_attrib,
                  char *out_name, unsigned int cap) {
    const struct find_t *ft = (const struct find_t *)find_t;
    unsigned int n;
    if (ft == NULL || out_attrib == NULL || out_name == NULL || cap == 0U) {
        return -1;
    }
    *out_attrib = (unsigned int)(unsigned char)ft->attrib;
    n = (unsigned int)strlen(ft->name);
    if (n >= cap) {
        n = cap - 1U;
    }
    memcpy(out_name, ft->name, n);
    out_name[n] = '\0';
    return (int)n;
}

int main(int argc, char **argv) {
    return rgx32_main(argc, (const char *const *)argv);
}
