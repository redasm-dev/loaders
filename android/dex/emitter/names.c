#include "dex/emitter/internal.h"
#include <inttypes.h>

typedef const char* (*DEXNameFn)(DEXParser*, u32);

static void _dex_emit_strings(RDContext* ctx, DEXParser* p, RDAddress base) {
    for(u32 i = 0; i < p->header.string_ids_size; i++) {
        DEXStringData sd;
        if(!dex_parser_get_string_data(p, i, &sd)) continue;

        /*
         * char[n + 1] so the type covers the terminator, which the renderer's
         * char-array path expects.
         * The uleb128 prefix stays untyped: it is neither text nor code, and a
         * detector cannot find the boundary on its own because a prefix byte
         * is very often printable.
         */
        rd_library_type(ctx, base + sd.text_off, "char", sd.nbytes + 1,
                        RD_TYPE_NONE);

        // the STR_IDS entry addresses the ITEM, not the text
        rd_auto_xref_add(ctx, base + sd.item_off, base + sd.data_off,
                         RD_DR_ADDRESS);
    }
}

static void _dex_emit_id_names(RDContext* ctx, DEXParser* p, RDAddress base,
                               DEXIdKind kind, u32 count, DEXNameFn get_name,
                               const char* what) {
    for(u32 i = 0; i < count; i++) {
        u32 off;
        if(!dex_parser_get_id(p, kind, i, &off)) break;

        const char* n = get_name(p, i);

        if(!n) {
            RD_LOG_WARN("cannot build a name for %s %" PRIu32, what, i);
            continue;
        }

        rd_auto_name(ctx, base + off, n);
    }
}

void dex_emit_names(RDContext* ctx, DEXParser* p, RDAddress base) {
    const DEXHeader* h = &p->header;

    _dex_emit_strings(ctx, p, base);

    // clang-format off
    _dex_emit_id_names(ctx, p, base, DEX_ID_PROTO, h->proto_ids_size, dex_parser_get_proto_name, "proto");
    _dex_emit_id_names(ctx, p, base, DEX_ID_METHOD, h->method_ids_size, dex_parser_get_method_name, "method");
    _dex_emit_id_names(ctx, p, base, DEX_ID_TYPE, h->type_ids_size, dex_parser_get_type_name, "type");
    _dex_emit_id_names(ctx, p, base, DEX_ID_FIELD, h->field_ids_size, dex_parser_get_field_name, "field");
    // clang-format on
}
