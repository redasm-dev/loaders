#include "sna.h"
#include "common.h"
#include "sna_format.h"

static bool sna_parse(RDLoader* ldr, const RDInput* input) {
    if(rd_stricmp(input->ext, "sna") != 0) return false;

    usize len = rd_reader_get_length(input->reader);

    switch(len) {
        case SNA_48K_SNAPSHOT:
        case SNA_128K_SNAPSHOT:
        case SNA_128K_EXT_SNAPSHOT: break;

        default: return false;
    }

    SNAFormat* sna = (SNAFormat*)ldr;
    if(!sna_read_header(input->reader, &sna->header)) return false;
    if(sna->header.int_flag != 0x00 && sna->header.int_flag != 0x04 && sna->header.int_flag != 0xFF) return false;
    if(sna->header.int_mode > 2) return false;

    if(sna->header.border_color > 7 && sna->header.border_color != 0x71 &&
       sna->header.border_color != 0xC9)
        return false;

    sna->length = len;
    sna->ram_start = rd_reader_tell(input->reader);
    sna->ram_length = len - rd_reader_tell(input->reader);
    return true;
}

static bool sna_load(RDLoader* ldr, const RDInput* input, RDContext* ctx) {
    zx_setup_string_terminators(ctx);

    SNAFormat* sna = (SNAFormat*)ldr;
    sna_init_registers(ctx, sna);

    switch(sna->length) {
        case SNA_48K_SNAPSHOT: return sna_load_48k(ctx, input->reader, sna);
        // case SNA_128K_SNAPSHOT: break;
        // case SNA_128K_EXT_SNAPSHOT: break;
        default: break;
    }

    return true;
}

static const char* sna_get_processor(const RDLoader* ldr) {
    RD_UNUSED(ldr);
    return "z80";
}

static const char* sna_get_name(const RDLoader* ldr) {
    const SNAFormat* sna = (const SNAFormat*)ldr;

    switch(sna->length) {
        case SNA_48K_SNAPSHOT: return "ZX Spectrum 48K snapshot";
        case SNA_128K_SNAPSHOT: return "ZX Spectrum 128K snapshot";

        case SNA_128K_EXT_SNAPSHOT:
            return "ZX Spectrum 128K snapshot (extended)";

        default: break;
    }

    return "ZX Spectrum Snapshot";
}

const RDLoaderPlugin SNA_LOADER = {
    .id = "zx_spectrum_sna",
    .instance_size = sizeof(SNAFormat),
    .parse = sna_parse,
    .load = sna_load,
    .get_processor = sna_get_processor,
    .get_name = sna_get_name,
};
