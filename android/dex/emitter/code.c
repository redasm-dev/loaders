#include "dex/emitter/internal.h"
#include <inttypes.h>
#include <string.h>

typedef struct DEXSkipRule {
    const char* option;
    const char* prefix;
} DEXSkipRule;

static const DEXSkipRule DEX_SKIP_RULES[] = {
    {"dex_skip_support", "Landroid/support/"},
    {"dex_skip_android", "Landroid/"},
    {"dex_skip_androidx", "Landroidx/"},
    {"dex_skip_google", "Lcom/google/"},
    {"dex_skip_java", "Ljava/"},
    {"dex_skip_java", "Ljavax/"},
    {"dex_skip_kotlin", "Lkotlin/"},
    {NULL, NULL},
};

static bool _dex_class_is_skipped(RDContext* ctx, const char* descriptor) {
    if(!descriptor) return false;

    for(const DEXSkipRule* r = DEX_SKIP_RULES; r->option; r++) {
        if(strncmp(descriptor, r->prefix, strlen(r->prefix)) != 0) continue;

        bool skip = false;
        rd_loader_options_get_bool(ctx, r->option, &skip);
        return skip;
    }

    return false;
}

static void _dex_emit_handlers(RDContext* ctx, DEXParser* p, RDAddress base,
                               const DEXCode* c, const DEXTry* t) {
    DEXHandlerIterator it;
    if(!dex_parser_handlers_begin(p, c, t, &it)) return;

    DEXHandler h;

    while(dex_parser_handlers_next(p, &it, &h)) {
        rd_auto_xref_add(ctx, base + t->start_off, base + h.off, RD_CR_JUMP);

        if(h.is_catch_all) {
            rd_add_comment_before(ctx, base + h.off, "catch all");
            continue;
        }

        const char* type = dex_parser_get_type_descriptor(p, h.type_idx);
        rd_add_comment_before(ctx, base + h.off,
                              rd_format("catch %s", type ? type : "?"));
    }
}

static void _dex_emit_tries(RDContext* ctx, DEXParser* p, RDAddress base,
                            const DEXCode* c) {
    if(!c->tries_size) return;

    rd_library_type(ctx, base + c->tries_off, "DEX_TRY_ITEM", c->tries_size,
                    RD_TYPE_NONE);

    for(u16 i = 0; i < c->tries_size; i++) {
        DEXTry t;
        if(!dex_parser_get_try(p, c, i, &t)) break;
        if(!t.handler_off) continue;

        rd_add_comment_before(ctx, base + t.start_off,
                              rd_format("try (%u instructions)", t.insn_count));

        _dex_emit_handlers(ctx, p, base, c, &t);
    }
}

static void _dex_emit_method(RDContext* ctx, DEXParser* p, RDAddress base,
                             const DEXMethod* m, bool skipped) {
    u32 id_off;
    if(!dex_parser_get_id(p, DEX_ID_METHOD, m->method_idx, &id_off)) return;

    char* name = rd_strdup(dex_parser_get_method_name(p, m->method_idx));
    RDAddress id = base + id_off;

    DEXCode c;

    if(skipped || !m->code_off) {
        rd_set_external(ctx, id, NULL, RD_EXT_IMPORTED);
        if(name) rd_library_name(ctx, id, name);
    }
    else if(dex_parser_get_code(p, m->code_off, &c)) {
        RDAddress insns = base + c.insns_off;

        rd_library_type(ctx, base + c.off, "DEX_CODE_ITEM", 0, RD_TYPE_NONE);

        if(name) {
            rd_library_name(ctx, id, rd_format("%s_entry", name));
            rd_library_name(ctx, insns, name);
        }

        rd_set_function(ctx, insns);
        _dex_emit_tries(ctx, p, base, &c);
    }

    rd_free(name);
}

static void _dex_emit_class(RDContext* ctx, DEXParser* p, RDAddress base,
                            const DEXClassDef* cd, bool skipped) {
    DEXMethodIterator it;
    if(!dex_parser_methods_begin(p, cd->class_data_off, &it)) return;

    DEXMethod m;
    while(dex_parser_methods_next(p, &it, &m))
        _dex_emit_method(ctx, p, base, &m, skipped);
}

void dex_emit_code(RDContext* ctx, DEXParser* p, RDAddress base) {
    u32 walked = 0, skipped = 0;

    for(u32 i = 0; i < p->header.class_defs_size; i++) {
        DEXClassDef cd;

        if(!dex_parser_get_class_def(p, i, &cd)) {
            RD_LOG_WARN("cannot read class_def %" PRIu32, i);
            continue;
        }

        if(!cd.class_data_off) continue;

        bool skip = _dex_class_is_skipped(
            ctx, dex_parser_get_type_descriptor(p, cd.class_idx));

        _dex_emit_class(ctx, p, base, &cd, skip);

        if(skip)
            skipped++;
        else
            walked++;
    }

    RD_LOG_INFO("walked %" PRIu32 " classes, skipped %" PRIu32, walked,
                skipped);
}
