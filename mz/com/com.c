#include "com.h"
#include "common/common.h"
#include <string.h>

#define COM_SEG_START 0x0100
#define COM_SEG_END 0x10000

static bool com_parse(RDLoader* ldr, const RDInput* input) {
    RD_UNUSED(ldr);
    if(rd_reader_expect_le16(input->reader, MZ_DOS_SIGNATURE)) return false;

    return !rd_stricmp(input->ext, "COM") &&
           rd_reader_get_length(input->reader) <= 0xff00;
}

static bool com_load(RDLoader* ldr, const RDInput* input, RDContext* ctx) {
    RD_UNUSED(ldr);

    usize len = rd_reader_get_length(input->reader);

    rd_map_segment(ctx, "MEM", COM_SEG_START, COM_SEG_END, RD_SP_RWX);
    rd_map_input_n(ctx, input->reader, 0, COM_SEG_START, len);
    rd_set_entry_point(ctx, COM_SEG_START, NULL);
    return true;
}

static const char* com_get_name(const RDLoader* ldr) {
    RD_UNUSED(ldr);
    return "COM Executable";
}

static const char* com_get_processor(const RDLoader* ldr) {
    RD_UNUSED(ldr);
    return "x86_16_real";
}

static const char* com_get_platform(const RDLoader* ldr) {
    RD_UNUSED(ldr);
    return "ms_dos";
}

const RDLoaderPlugin COM = {
    .id = "dos_com",
    .get_name = com_get_name,
    .get_processor = com_get_processor,
    .get_platform = com_get_platform,
    .parse = com_parse,
    .load = com_load,
};
