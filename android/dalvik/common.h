#pragma once

#include "dex/parser/parser.h"

typedef struct DalvikDex {
    RDAddress base;
    DEXParser* parser; // NULL: no valid DEX here (cached, not retried)
} DalvikDex;

typedef struct Dalvik {
    DalvikDex** dex;
    usize count, capacity;

    const DalvikDex* current;
    char reg_buf[8];
} Dalvik;
