#pragma once

#include "dex/parser/parser.h"
#include <redasm/redasm.h>

bool dex_emit(RDContext* ctx, DEXParser* p, RDAddress base, usize index);
void dex_emit_get_options(RDPluginOptionBuilder* b);
