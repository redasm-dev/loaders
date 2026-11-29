#pragma once

#include "dex/format.h"
#include <redasm/redasm.h>

typedef struct DEXFile {
    RDOffset origin;

    u32 version;
    DEXHeader header;
    RDScratchBuffer* raw_buf;
    RDScratchBuffer* string_buf;
    RDScratchBuffer* name_buf;
} DEXFile;

bool dex_file_open(DEXFile* self, RDReader* r);
void dex_file_close(DEXFile* self);
bool dex_file_validate_header(const DEXFile* self);
bool dex_file_validate_checksum(const DEXFile* self, RDReader* r);
bool dex_file_validate_signature(const DEXFile* self, RDReader* r);
