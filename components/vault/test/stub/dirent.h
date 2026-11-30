#pragma once
typedef struct { int unused; } DIR;
struct dirent { unsigned char d_type; char d_name[256]; };
#define DT_DIR 4
#define DT_REG 8
