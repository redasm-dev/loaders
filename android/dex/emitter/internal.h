#pragma once

#include "dex/parser/parser.h"
#include <redasm/redasm.h>

void dex_emit_sections(RDContext* ctx, DEXParser* p, RDAddress base);
void dex_emit_code(RDContext* ctx, DEXParser* p, RDAddress base);
void dex_emit_names(RDContext* ctx, DEXParser* p, RDAddress base);
