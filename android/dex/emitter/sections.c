#include "dex/emitter/internal.h"
#include <inttypes.h>

#define DEX_TYPE_LIST_ELEM_SIZE 2   // u16 type_idx
#define DEX_OFFSET_LIST_ELEM_SIZE 4 // u32 offset

static void _dex_emit_table(RDContext* ctx, const DEXParser* p, RDAddress base,
                            u16 type, const char* tname) {
    const DEXMapItem* it = dex_parser_find_item(p, type);
    if(!it || !it->size) return;

    RDType t;
    if(!rd_type_init(&t, tname, it->size, RD_TYPE_NONE, ctx)) {
        RD_LOG_FAIL("unknown type '%s'", tname);
        return;
    }

    // in multidex an overrun would spill onto the next DEX
    if((u64)it->offset + rd_type_size(&t, ctx) > p->header.file_size) {
        RD_LOG_WARN("%s table @ %" PRIu32 " exceeds file_size", tname,
                    it->offset);
        return;
    }

    rd_library_type(ctx, base + it->offset, tname, it->size, RD_TYPE_NONE);
}

static void _dex_emit_call_sites(RDContext* ctx, DEXParser* p, RDAddress base) {
    u32 off;

    for(u32 i = 0; dex_parser_get_id(p, DEX_ID_CALL_SITE, i, &off); i++) {
        u32 dataoff;
        if(!dex_parser_read_le32(p, off, &dataoff)) continue;
        if(dataoff >= p->header.file_size) continue;

        rd_auto_xref_add(ctx, base + off, base + dataoff, RD_DR_ADDRESS);
    }
}

static void _dex_emit_lists(RDContext* ctx, DEXParser* p, RDAddress base,
                            u16 type, u32 elem_size, const char* elem_type) {
    const DEXMapItem* it = dex_parser_find_item(p, type);
    if(!it || !it->size) return;

    u32 off = it->offset;

    for(u32 i = 0; i < it->size; i++) {
        DEXList l;

        if(!dex_parser_get_list(p, off, elem_size, &l) ||
           (type == DEX_TYPE_TYPE_LIST && !l.count)) {
            RD_LOG_WARN("malformed list @ %" PRIu32, off);
            break;
        }

        rd_library_type(ctx, base + l.off, "u32", 0, RD_TYPE_NONE); // count

        if(l.count) {
            rd_library_type(ctx, base + l.items_off, elem_type, l.count,
                            RD_TYPE_NONE);
        }

        u64 next = rd_align_up(l.end, sizeof(u32));
        if(next >= p->header.file_size) break;
        off = (u32)next;
    }
}

void dex_emit_sections(RDContext* ctx, DEXParser* p, RDAddress base) {
    // clang-format off

    // fixed stride
    _dex_emit_table(ctx, p, base, DEX_TYPE_CALL_SITE_ID_ITEM, "u32");
    _dex_emit_table(ctx, p, base, DEX_TYPE_METHOD_HANDLE_ITEM, "DEX_METHOD_HANDLE");
    _dex_emit_call_sites(ctx, p, base);

    // length-prefixed
    _dex_emit_lists(ctx, p, base, DEX_TYPE_TYPE_LIST, DEX_TYPE_LIST_ELEM_SIZE, "u16");
    _dex_emit_lists(ctx, p, base, DEX_TYPE_ANNOTATION_SET_ITEM, DEX_OFFSET_LIST_ELEM_SIZE, "u32");
    _dex_emit_lists(ctx, p, base, DEX_TYPE_ANNOTATION_SET_REF_LIST, DEX_OFFSET_LIST_ELEM_SIZE, "u32");

    // clang-format on
}
