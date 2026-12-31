#include "dex/emitter/emitter.h"
#include "dex/emitter/internal.h"
#include <inttypes.h>
#include <stdio.h>

#define DEX_BLOCK_SIZE 4096

typedef struct DEXSectionInfo {
    u16 type;
    const char* name;
    u32 perm;
} DEXSectionInfo;

static const DEXSectionInfo DEX_SECTIONS[] = {
    {DEX_TYPE_HEADER_ITEM, "HEADER", RD_SP_R},
    {DEX_TYPE_STRING_ID_ITEM, "STR_IDS", RD_SP_R},
    {DEX_TYPE_TYPE_ID_ITEM, "TYPE_IDS", RD_SP_R},
    {DEX_TYPE_PROTO_ID_ITEM, "PROTO_IDS", RD_SP_R},
    {DEX_TYPE_FIELD_ID_ITEM, "FIELD_IDS", RD_SP_R},
    {DEX_TYPE_METHOD_ID_ITEM, "METHOD_IDS", RD_SP_R},
    {DEX_TYPE_CLASS_DEF_ITEM, "CLASS_DEFS", RD_SP_R},
    {DEX_TYPE_CALL_SITE_ID_ITEM, "CALL_SITE_IDS", RD_SP_R},
    {DEX_TYPE_METHOD_HANDLE_ITEM, "METHOD_HANDLES", RD_SP_R},
    {DEX_TYPE_MAP_LIST, "MAP", RD_SP_R},
    {DEX_TYPE_TYPE_LIST, "TYPE_LISTS", RD_SP_R},
    {DEX_TYPE_ANNOTATION_SET_REF_LIST, "ANN_SET_REFS", RD_SP_R},
    {DEX_TYPE_ANNOTATION_SET_ITEM, "ANN_SETS", RD_SP_R},
    {DEX_TYPE_CLASS_DATA_ITEM, "CLASS_DATA", RD_SP_R},
    {DEX_TYPE_CODE_ITEM, "CODE", RD_SP_RX},
    {DEX_TYPE_STRING_DATA_ITEM, "STRINGS", RD_SP_R},
    {DEX_TYPE_DEBUG_INFO_ITEM, "DEBUG_INFO", RD_SP_R},
    {DEX_TYPE_ANNOTATION_ITEM, "ANNOTATIONS", RD_SP_R},
    {DEX_TYPE_ENCODED_ARRAY_ITEM, "ENCODED_ARRAYS", RD_SP_R},
    {DEX_TYPE_ANNOTATIONS_DIRECTORY_ITEM, "ANN_DIRS", RD_SP_R},
    {DEX_TYPE_HIDDENAPI_CLASS_DATA_ITEM, "HIDDENAPI", RD_SP_R},
};

static const DEXSectionInfo* _dex_section_info(u16 type) {
    for(usize i = 0; i < sizeof(DEX_SECTIONS) / sizeof(DEX_SECTIONS[0]); i++) {
        if(DEX_SECTIONS[i].type == type) return &DEX_SECTIONS[i];
    }

    return NULL;
}

typedef struct DEXCopy {
    RDContext* ctx;
    RDAddress address;
    bool ok;
} DEXCopy;

static void _dex_copy_block(const RDReaderBlock* b) {
    DEXCopy* c = (DEXCopy*)b->userdata;
    if(rd_write(c->ctx, c->address, b->data, b->length) != b->length)
        c->ok = false;
    c->address += b->length;
}

static bool _dex_emit_bytes(RDContext* ctx, DEXParser* p, RDAddress base,
                            const DEXSection* s) {
    RDOffset src = p->origin + s->offset;
    RDAddress dst = base + s->offset;

    // standalone .dex: keep the link between addresses and file offsets
    // if(p->reader == rd_get_input_reader(ctx))
    //     return rd_map_input_n(ctx, src, dst, s->size);

    DEXCopy c = {.ctx = ctx, .address = dst, .ok = true};

    rd_reader_save(p->reader);
    rd_reader_seek(p->reader, src);
    usize n = rd_reader_read_block(p->reader, s->size, DEX_BLOCK_SIZE,
                                   _dex_copy_block, &c);
    rd_reader_clear_error(p->reader);
    rd_reader_restore(p->reader);

    return c.ok && n == s->size;
}

static bool _dex_emit_segments(RDContext* ctx, DEXParser* p, RDAddress base,
                               usize index) {
    bool ok = false;

    for(u32 i = 0; i < p->nsections; i++) {
        const DEXSection* s = &p->sections[i];
        const DEXSectionInfo* info = _dex_section_info(s->type);

        char unknown[16];
        const char* name;
        u32 perm;

        if(info) {
            name = info->name;
            perm = info->perm;
        }
        else {
            /*
             * Unknown type from a newer DEX revision.
             * Map it anyway: dropping it would leave an address space hole and
             * make its bytes unreachable, which is worse than an oddly named
             * segment.
             */
            snprintf(unknown, sizeof(unknown), "MAP_%04" PRIX16, s->type);
            name = unknown; // not rd_format: 'name' is formatted again below
            perm = RD_SP_R;
            RD_LOG_WARN("unknown map type %04" PRIx16 " @ %" PRIu32, s->type,
                        s->offset);
        }

        // classes.dex: HEADER, classes2.dex: HEADER2, ...
        if(index) name = rd_format("%s%zu", name, index + 1);

        if(!rd_map_segment_n(ctx, name, base + s->offset, s->size, perm)) {
            RD_LOG_FAIL("cannot map segment '%s' @ %" PRIu32, name, s->offset);
            continue;
        }

        if(!_dex_emit_bytes(ctx, p, base, s)) {
            RD_LOG_FAIL("cannot fill segment '%s'", name);
            continue;
        }

        ok = true;
    }

    return ok;
}

static void _dex_emit_id_table(RDContext* ctx, const DEXParser* p,
                               RDAddress base, u32 off, u32 size, u32 stride,
                               const char* tname) {
    if(!off && !size) return; // absent section, legal

    if(!off || !size) {
        RD_LOG_WARN("'%s' has off=%" PRIu32 " size=%" PRIu32
                    " (must be both zero or both non-zero)",
                    tname, off, size);
        return;
    }

    if((u64)off + ((u64)size * stride) > p->header.file_size) {
        RD_LOG_WARN("'%s' table @ %" PRIu32 " exceeds file_size", tname, off);
        return;
    }

    rd_library_type(ctx, base + off, tname, size, RD_TYPE_NONE);
}

static void _dex_emit_id_tables(RDContext* ctx, const DEXParser* p,
                                RDAddress base) {
    const DEXHeader* h = &p->header;

    // clang-format off
    _dex_emit_id_table(ctx, p, base, h->string_ids_off, h->string_ids_size, DEX_STRING_ID_SIZE, "DEX_STRING_ID");
    _dex_emit_id_table(ctx, p, base, h->type_ids_off, h->type_ids_size, DEX_TYPE_ID_SIZE, "DEX_TYPE_ID");
    _dex_emit_id_table(ctx, p, base, h->proto_ids_off, h->proto_ids_size, DEX_PROTO_ID_SIZE, "DEX_PROTO_ID");
    _dex_emit_id_table(ctx, p, base, h->field_ids_off, h->field_ids_size, DEX_FIELD_ID_SIZE, "DEX_FIELD_ID");
    _dex_emit_id_table(ctx, p, base, h->method_ids_off, h->method_ids_size, DEX_METHOD_ID_SIZE, "DEX_METHOD_ID");
    _dex_emit_id_table(ctx, p, base, h->class_defs_off, h->class_defs_size, DEX_CLASS_DEF_SIZE, "DEX_CLASS_DEF");
    // clang-format on
}

bool dex_emit(RDContext* ctx, DEXParser* p, RDAddress base, usize index) {
    if(!ctx || !p) return false;

    if(!dex_parser_check_checksum(p))
        RD_LOG_WARN("DEX checksum mismatch (file may be packed or patched)");

    if(!dex_parser_check_signature(p))
        RD_LOG_WARN("DEX signature mismatch (file may be packed or patched)");

    if(!_dex_emit_segments(ctx, p, base, index)) return false;

    rd_library_sregval(ctx, base, "dex", base);

    rd_library_type(ctx, base, "DEX_HEADER", 0, RD_TYPE_NONE);
    _dex_emit_id_tables(ctx, p, base);

    dex_emit_sections(ctx, p, base);
    dex_emit_code(ctx, p, base);
    dex_emit_names(ctx, p, base);
    return true;
}

void dex_emit_get_options(RDPluginOptionBuilder* b) {
    // clang-format off
    rd_plugin_options_set_group(b, "Framework");
    rd_plugin_options_add_bool(b, "dex_skip_android", "Skip android.*", NULL, true);
    rd_plugin_options_add_bool(b, "dex_skip_java", "Skip java.* and javax.*", NULL, true);

    rd_plugin_options_set_group(b, "Bundled libraries");
    rd_plugin_options_add_bool(b, "dex_skip_support", "Skip android.support.*", NULL, true);
    rd_plugin_options_add_bool(b, "dex_skip_androidx", "Skip androidx.*", NULL, true);
    rd_plugin_options_add_bool(b, "dex_skip_google", "Skip com.google.*", NULL, true);
    rd_plugin_options_add_bool(b, "dex_skip_kotlin", "Skip kotlin.*", NULL, true);
    // clang-format on
}
