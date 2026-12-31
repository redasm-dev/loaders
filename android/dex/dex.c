#include "dex.h"
#include "dex/emitter/emitter.h"
#include "dex/parser/parser.h"
#include <inttypes.h>

typedef struct DEXLoader {
    u32 version;
} DEXLoader;

// the parser borrows 'r': it is opened and closed within each callback
static DEXParser* _dex_open(RDReader* r) {
    rd_reader_seek(r, 0);

    DEXParser* p = dex_parser_open(r);
    if(!p) return NULL;

    u64 avail = rd_reader_get_length(r) - p->origin;

    if(p->header.file_size > avail) {
        RD_LOG_FAIL("file_size %" PRIu32 " exceeds input length %" PRIu64,
                    p->header.file_size, avail);
        dex_parser_close(p);
        return NULL;
    }

    return p;
}

static bool dex_parse(RDLoader* ldr, const RDInput* input) {
    DEXParser* p = _dex_open(input->reader);
    if(!p) return false;

    ((DEXLoader*)ldr)->version = p->version;
    dex_parser_close(p);
    return true;
}

static bool dex_load(RDLoader* ldr, const RDInput* input, RDContext* ctx) {
    RD_UNUSED(ldr);

    DEXParser* p = _dex_open(input->reader);
    if(!p) return false;

    rd_kb_load(ctx, "platform/android/dex");
    bool ok = dex_emit(ctx, p, 0, 0);

    dex_parser_close(p);
    return ok;
}

static const char* dex_get_name(const RDLoader* ldr) {
    const DEXLoader* dex = (const DEXLoader*)ldr;
    return rd_format("Dalvik Executable Version %03" PRIu32, dex->version);
}

static const char* dex_get_processor(const RDLoader* ldr) {
    RD_UNUSED(ldr);
    return "android_dalvik";
}

static void dex_get_options(RDLoader* ldr, RDPluginOptionBuilder* b) {
    RD_UNUSED(ldr);
    dex_emit_get_options(b);
}

const RDLoaderPlugin DEX = {
    .id = "android_dex",
    .instance_size = sizeof(DEXLoader),
    .parse = dex_parse,
    .load = dex_load,
    .get_name = dex_get_name,
    .get_processor = dex_get_processor,
    .get_options = dex_get_options,
};
