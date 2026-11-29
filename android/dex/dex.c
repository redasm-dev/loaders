#include "dex.h"
#include "dex/file.h"
#include "dex/load.h"
#include <inttypes.h>

static bool dex_parse(RDLoader* ldr, const RDParseRequest* req) {
    DEXFile* dex = (DEXFile*)ldr;
    if(!dex_file_open(dex, req->input)) return false;

    u64 avail = rd_reader_get_length(req->input) - dex->origin;

    if(dex->header.file_size > avail) {
        RD_LOG_FAIL("file_size %" PRIu32 " exceeds input length %" PRIu64,
                    dex->header.file_size, avail);
        dex_file_close(dex);
        return false;
    }

    return true;
}

static bool dex_load(RDLoader* ldr, RDContext* ctx) {
    rd_kb_load(ctx, "platform/android/dex");
    return dex_file_load((DEXFile*)ldr, ctx, rd_get_input_reader(ctx), 0);
}

static void dex_destroy(RDLoader* ldr) {
    DEXFile* dex = (DEXFile*)ldr;
    dex_file_close(dex);
}

static const char* dex_get_name(const RDLoader* ldr) {
    const DEXFile* dex = (const DEXFile*)ldr;
    return rd_format("Android DEX Version %03" PRIu32, dex->version);
}

static const char* dex_get_processor(const RDLoader* ldr) {
    RD_UNUSED(ldr);
    return "android_dalvik";
}

static void dex_get_options(RDLoader* ldr, RDLoaderOptionBuilder* b) {
    RD_UNUSED(ldr);

    // clang-format off
    rd_loader_options_set_group(b, "Framework");
    rd_loader_options_add_bool(b, "skip_android", "Skip android.*", NULL, true);
    rd_loader_options_add_bool(b, "skip_java", "Skip java.* and javax.*", NULL, true);
 
    rd_loader_options_set_group(b, "Bundled libraries");
    rd_loader_options_add_bool(b, "skip_support", "Skip android.support.*", NULL, true);
    rd_loader_options_add_bool(b, "skip_androidx", "Skip androidx.*", NULL, true);
    rd_loader_options_add_bool(b, "skip_google", "Skip com.google.*", NULL, true);
    rd_loader_options_add_bool(b, "skip_kotlin", "Skip kotlin.*", NULL, true);
    // clang-format on
}

const RDLoaderPlugin DEX = {
    .id = "android_dex",
    .instance_size = sizeof(DEXFile),
    .destroy = dex_destroy,
    .parse = dex_parse,
    .load = dex_load,
    .get_name = dex_get_name,
    .get_processor = dex_get_processor,
    .get_options = dex_get_options,
};
