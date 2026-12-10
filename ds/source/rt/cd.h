#pragma once
#include <stdint.h>

typedef struct {
    const char *name;
    uint32_t lba;
    uint32_t size;
    int form2;
} cd_file;

extern const cd_file cd_files[];
extern const int cd_file_count;
