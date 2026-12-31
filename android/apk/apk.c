#include "apk.h"
#include "dex/emitter/emitter.h"
#include "dex/parser/parser.h"
#include <inttypes.h>
#include <string.h>

static const char* _apk_dex_name(usize i) { // 0-based slot index
    return i ? rd_format("classes%zu.dex", i + 1) : "classes.dex";
}

// "classes.dex" -> 1, "classesN.dex" -> N (N >= 2, no leading zeros), else 0
static usize _apk_dex_index(const char* name) {
    if(strncmp(name, "classes", 7) != 0) return 0;
    name += 7;

    if(!strcmp(name, ".dex")) return 1;
    if(*name < '2' || *name > '9')
        return 0; // rejects classes1.dex, classes02.dex

    usize n = 0;
    while(*name >= '0' && *name <= '9') {
        n = (n * 10) + (usize)(*name++ - '0');
        if(n > 0xFFFF) return 0; // no ZIP can hold more entries than that
    }

    return strcmp(name, ".dex") ? 0 : n;
}

// one pass over the archive; returns how many DEX files form the sequence
static usize _apk_collect(RDZip* zip, RDZipEntry* slots, usize count) {
    RDZipIterator it = rd_zip_begin(zip);
    RDZipEntry e;

    while(rd_zip_next(zip, &it, &e)) {
        const char* name = rd_zip_get_name(zip, e);
        if(!name) continue;

        // directories end with '/', so they never parse as a DEX name
        usize n = _apk_dex_index(name);
        if(!n) continue;

        // more than the archive's entries: can't be in the sequence
        if(n > count) {
            RD_LOG_WARN("'%s' ignored: out of sequence", name);
            continue;
        }

        if(slots[n - 1].handle) {
            RD_LOG_WARN("duplicate '%s' ignored", name);
            continue;
        }

        slots[n - 1] = e;
    }

    // Android loads classes.dex, classes2.dex, ... up to the first gap
    usize m = 0;
    while(m < count && slots[m].handle)
        m++;

    for(usize i = m; i < count; i++) {
        if(slots[i].handle) {
            RD_LOG_WARN("'%s' is after a gap: never loaded by Android",
                        _apk_dex_name(i));
        }
    }

    return m;
}

static bool _apk_load_dex(RDZip* zip, RDContext* ctx, RDZipEntry e,
                          RDScratchBuffer* buf, RDAddress base, usize index,
                          u32* size) {
    RDZipStat st;
    if(!rd_zip_stat(zip, e, &st)) return false;

    if(!st.is_supported) { // Android reads any method it doesn't know as STORED
        RD_LOG_WARN("unexpected compression method %u, reading as stored",
                    (unsigned)st.method);
    }

    bool ok = st.is_supported ? rd_zip_extract(zip, e, buf)
                              : rd_zip_dump(zip, e, buf);
    if(!ok) return false;

    RDReader* r = rd_reader_open_scratch(buf);
    if(!r) return false;

    DEXParser* p = dex_parser_open(r);
    ok = p != NULL;

    if(ok) {
        if(p->header.file_size > rd_scratch_length(buf)) {
            RD_LOG_FAIL("'%s': file_size %" PRIu32 " exceeds its length",
                        _apk_dex_name(index), p->header.file_size);
            ok = false;
        }
        else {
            ok = dex_emit(ctx, p, base, index);
            if(ok) *size = p->header.file_size;
        }

        dex_parser_close(p);
    }

    rd_reader_close(r); // before buf is refilled by the next extract
    return ok;
}

static bool apk_parse(RDLoader* ldr, const RDInput* input) {
    RD_UNUSED(ldr);

    if(rd_stricmp(input->ext, "APK")) return false;

    RDZip* zip = rd_zip_open(input->reader);
    if(!zip) return false;

    bool ok = rd_zip_find(zip, "classes.dex", NULL);
    rd_zip_close(zip);
    return ok;
}

static bool apk_load(RDLoader* ldr, const RDInput* input, RDContext* ctx) {
    RD_UNUSED(ldr);

    RDZip* zip = rd_zip_open(input->reader);
    if(!zip) return false;

    rd_kb_load(ctx, "platform/android/dex");

    usize count = rd_zip_get_count(zip);
    RDZipEntry* slots = count ? rd_alloc0(count, sizeof(*slots)) : NULL;
    usize n = slots ? _apk_collect(zip, slots, count) : 0;

    RDScratchBuffer* buf = rd_scratch_create();
    RDAddress base = 0;
    usize loaded = 0;

    for(usize i = 0; i < n; i++) {
        u32 size;
        if(!_apk_load_dex(zip, ctx, slots[i], buf, base, i, &size)) break;

        base = rd_align_up(base + size, 0x1000);
        loaded++;
    }

    rd_scratch_destroy(buf);
    rd_free(slots);
    rd_zip_close(zip);
    return loaded > 0;
}

static const char* apk_get_name(const RDLoader* ldr) {
    RD_UNUSED(ldr);
    return "Android Package";
}

static const char* apk_get_processor(const RDLoader* ldr) {
    RD_UNUSED(ldr);
    return "android_dalvik";
}

static void apk_get_options(RDLoader* ldr, RDPluginOptionBuilder* b) {
    RD_UNUSED(ldr);
    dex_emit_get_options(b);
}

const RDLoaderPlugin APK = {
    .id = "android_apk",
    .get_name = apk_get_name,
    .get_processor = apk_get_processor,
    .get_options = apk_get_options,
    .parse = apk_parse,
    .load = apk_load,
};
