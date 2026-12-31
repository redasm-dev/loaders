#pragma once

#include "ne/entries.h"
#include "ne/format.h"

void ne_load_exports(NEFormat* ne, RDContext* ctx, RDReader* r,
                     const NEEntrySlice* entries);
