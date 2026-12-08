#include "load.h"
#include "dex/classes.h"
#include "dex/map.h"
#include "dex/sections.h"
#include "dex/strings.h"
#include <inttypes.h>

static void _dex_type_table(RDContext* ctx, u32 off, u32 size,
                            const char* tname) {
    if(!off && !size) return; // absent section, legal

    if(!off || !size) {
        RD_LOG_WARN("'%s' has off=%" PRIu32 " size=%" PRIu32
                    " (must be both zero or both non-zero)",
                    tname, off, size);
        return;
    }

    rd_library_type(ctx, off, tname, size, RD_TYPE_NONE);
}

static void _dex_name_strings(RDContext* ctx, RDReader* r, DEXFile* dex) {
    const DEXHeader* hdr = &dex->header;

    for(u32 i = 0; i < hdr->string_ids_size; i++) {
        u32 dataoff;
        if(!dex_get_string_offset(r, hdr, i, &dataoff)) continue;

        RDAddress text;
        usize nbytes;
        if(!dex_string_extent(r, hdr, dataoff, &text, &nbytes)) continue;

        /*
         * char[n + 1] so the type covers the terminator, which the
         * renderer's char-array path expects.
         * The uleb128 prefix stays untyped: it is neither text nor code, and a
         * detector cannot find the boundary on its own because a prefix byte is
         * very often printable.
         */
        rd_library_type(ctx, text, "char", nbytes + 1, RD_TYPE_NONE);

        // the STR_IDS entry addresses the ITEM, not the text
        rd_auto_xref_add(ctx,
                         hdr->string_ids_off + ((u64)i * DEX_STRING_ID_SIZE),
                         dataoff, RD_DR_ADDRESS);
    }
}

static void _dex_name_protos(RDContext* ctx, RDReader* r, DEXFile* dex) {
    for(u32 i = 0; i < dex->header.proto_ids_size; i++) {
        const char* n = dex_proto_name(r, dex, i);

        if(!n) {
            RD_LOG_WARN("cannot build a name for proto %" PRIu32, i);
            continue;
        }

        u64 addr = dex->header.proto_ids_off + ((u64)i * DEX_PROTO_ID_SIZE);
        rd_auto_name(ctx, addr, n);
    }
}

static void _dex_name_methods(RDContext* ctx, RDReader* r, DEXFile* dex) {
    for(u32 i = 0; i < dex->header.method_ids_size; i++) {
        const char* n = dex_method_name(r, dex, i);

        if(!n) {
            RD_LOG_WARN("cannot build a name for method %" PRIu32, i);
            continue;
        }

        u64 addr = dex->header.method_ids_off + ((u64)i * DEX_METHOD_ID_SIZE);
        rd_auto_name(ctx, addr, n);
    }
}

static void _dex_name_types(RDContext* ctx, RDReader* r, DEXFile* dex) {
    for(u32 i = 0; i < dex->header.type_ids_size; i++) {
        const char* n = dex_type_name(r, dex, i);

        if(!n) {
            RD_LOG_WARN("cannot build a name for type %" PRIu32, i);
            continue;
        }

        u64 addr = dex->header.type_ids_off + ((u64)i * DEX_TYPE_ID_SIZE);
        rd_auto_name(ctx, addr, n);
    }
}

static void _dex_name_fields(RDContext* ctx, RDReader* r, DEXFile* dex) {
    for(u32 i = 0; i < dex->header.field_ids_size; i++) {
        const char* n = dex_field_name(r, dex, i);
        if(!n) continue;

        u64 addr = dex->header.field_ids_off + ((u64)i * DEX_FIELD_ID_SIZE);
        rd_auto_name(ctx, addr, n);
    }
}

bool dex_file_load(DEXFile* self, RDContext* ctx, RDReader* src,
                   RDAddress base) {
    if(!self || !ctx) return false;

    if(base) {
        RD_LOG_FAIL("DEX at base %" PRIX64 ": non-zero bases are not "
                    "supported yet",
                    (u64)base);
        return false;
    }

    // NULL: the DEX is the context's input (standalone .dex)
    RDReader* r = src ? src : rd_get_input_reader(ctx);

    if(!dex_file_validate_checksum(self, r))
        RD_LOG_WARN("DEX checksum mismatch (file may be packed or patched)");

    if(!dex_file_validate_signature(self, r))
        RD_LOG_WARN("DEX signature mismatch (file may be packed or patched)");

    DEXMap map;
    if(!dex_read_map(r, self, &map)) return false;
    if(!dex_map_segments(ctx, self, &map, src)) return false;

    // from here on the address space is the source of truth
    dex_type_sections(ctx, r, self, &map);

    rd_library_type(ctx, 0, "DEX_HEADER", 0, RD_TYPE_NONE);

    // clang-format off
    _dex_type_table(ctx, self->header.string_ids_off, self->header.string_ids_size, "DEX_STRING_ID");
    _dex_type_table(ctx, self->header.type_ids_off, self->header.type_ids_size, "DEX_TYPE_ID");
    _dex_type_table(ctx, self->header.proto_ids_off, self->header.proto_ids_size, "DEX_PROTO_ID");
    _dex_type_table(ctx, self->header.field_ids_off, self->header.field_ids_size, "DEX_FIELD_ID");
    _dex_type_table(ctx, self->header.method_ids_off, self->header.method_ids_size, "DEX_METHOD_ID");
    _dex_type_table(ctx, self->header.class_defs_off, self->header.class_defs_size, "DEX_CLASS_DEF");
    // clang-format on

    dex_walk_classes(ctx, r, self);
    _dex_name_strings(ctx, r, self);
    _dex_name_protos(ctx, r, self);
    _dex_name_methods(ctx, r, self);
    _dex_name_types(ctx, r, self);
    _dex_name_fields(ctx, r, self);

    return true;
}

void dex_file_get_options(RDLoaderOptionBuilder* b) {
    // clang-format off
    rd_loader_options_set_group(b, "Framework");
    rd_loader_options_add_bool(b, "dex_skip_android", "Skip android.*", NULL, true);
    rd_loader_options_add_bool(b, "dex_skip_java", "Skip java.* and javax.*", NULL, true);
 
    rd_loader_options_set_group(b, "Bundled libraries");
    rd_loader_options_add_bool(b, "dex_skip_support", "Skip android.support.*", NULL, true);
    rd_loader_options_add_bool(b, "dex_skip_androidx", "Skip androidx.*", NULL, true);
    rd_loader_options_add_bool(b, "dex_skip_google", "Skip com.google.*", NULL, true);
    rd_loader_options_add_bool(b, "dex_skip_kotlin", "Skip kotlin.*", NULL, true);
    // clang-format on
}
