#pragma once

#include "dex/file.h"

bool dex_read_map(RDReader* r, const DEXFile* dex, DEXMap* map);
bool dex_map_segments(RDContext* ctx, const DEXFile* dex, const DEXMap* map,
                      RDReader* src);
const DEXMapItem* dex_map_find(const DEXMap* map, u16 type);
