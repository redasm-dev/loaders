#pragma once

#include "dex/file.h"

#define DEX_TYPE_HEADER_ITEM 0x0000
#define DEX_TYPE_STRING_ID_ITEM 0x0001
#define DEX_TYPE_TYPE_ID_ITEM 0x0002
#define DEX_TYPE_PROTO_ID_ITEM 0x0003
#define DEX_TYPE_FIELD_ID_ITEM 0x0004
#define DEX_TYPE_METHOD_ID_ITEM 0x0005
#define DEX_TYPE_CLASS_DEF_ITEM 0x0006
#define DEX_TYPE_CALL_SITE_ID_ITEM 0x0007  // 038+
#define DEX_TYPE_METHOD_HANDLE_ITEM 0x0008 // 038+
#define DEX_TYPE_MAP_LIST 0x1000
#define DEX_TYPE_TYPE_LIST 0x1001
#define DEX_TYPE_ANNOTATION_SET_REF_LIST 0x1002
#define DEX_TYPE_ANNOTATION_SET_ITEM 0x1003
#define DEX_TYPE_CLASS_DATA_ITEM 0x2000
#define DEX_TYPE_CODE_ITEM 0x2001
#define DEX_TYPE_STRING_DATA_ITEM 0x2002
#define DEX_TYPE_DEBUG_INFO_ITEM 0x2003
#define DEX_TYPE_ANNOTATION_ITEM 0x2004
#define DEX_TYPE_ENCODED_ARRAY_ITEM 0x2005
#define DEX_TYPE_ANNOTATIONS_DIRECTORY_ITEM 0x2006
#define DEX_TYPE_HIDDENAPI_CLASS_DATA_ITEM 0xF000 // 039+

#define DEX_MAX_MAP_ITEMS 64

typedef struct DEXMapItem {
    u16 type;
    u16 unused;
    u32 size;   // item COUNT, not bytes
    u32 offset; // from start of file
} DEXMapItem;

typedef struct DEXMap {
    DEXMapItem items[DEX_MAX_MAP_ITEMS];
    u32 count;
} DEXMap;

bool dex_read_map(RDReader* r, const DEXFile* dex, DEXMap* map);
bool dex_map_segments(RDContext* ctx, const DEXFile* dex, const DEXMap* map);
const DEXMapItem* dex_map_find(const DEXMap* map, u16 type);
