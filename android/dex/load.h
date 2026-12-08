#pragma once

#include "dex/file.h"

/*
 * Verify, map and emit one DEX into the context.
 *
 * src:  reader over this DEX's original bytes, positioned so that
 *       self->origin is the DEX magic (checksum, signature and map list are
 *       read from it, before anything is mapped).
 * base: address the DEX is mapped at.
 *
 * Does not load the KB: that happens once per context, in the plugin.
 * NOTE: only base == 0 is supported until the emitters add 'base' to every
 *       address they write.
 */
bool dex_file_load(DEXFile* self, RDContext* ctx, RDReader* src,
                   RDAddress base);
void dex_file_get_options(RDLoaderOptionBuilder* b);
