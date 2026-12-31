#include "exe.h"
#include <string.h>

#define PSXEXE_SIGNATURE_SIZE 8
#define PSXEXE_SIGNATURE "PS-X EXE"
#define PSXEXE_TEXT_OFFSET 0x00000800
#define PSX_USER_RAM_START 0x80000000
#define PSX_USER_RAM_END 0x80200000

typedef struct PsxExeHeader {
    char id[PSXEXE_SIGNATURE_SIZE];
    u32 text, data;
    u32 pc0, gp0;
    u32 t_addr, t_size;
    u32 d_addr, d_size;
    u32 b_addr, b_size;
    u32 s_addr, s_size;
    u32 SavedSP, SavedFP, SavedGP, SavedRA, SavedS0;
} PsxExeHeader;

static bool psx_parse(RDLoader* ldr, const RDInput* ipnut) {
    PsxExeHeader* h = (PsxExeHeader*)ldr;

    rd_reader_read_exact(ipnut->reader, h->id, sizeof(h->id));
    rd_reader_read_le32(ipnut->reader, &h->text);
    rd_reader_read_le32(ipnut->reader, &h->data);
    rd_reader_read_le32(ipnut->reader, &h->pc0);
    rd_reader_read_le32(ipnut->reader, &h->gp0);
    rd_reader_read_le32(ipnut->reader, &h->t_addr);
    rd_reader_read_le32(ipnut->reader, &h->t_size);
    rd_reader_read_le32(ipnut->reader, &h->d_addr);
    rd_reader_read_le32(ipnut->reader, &h->d_size);
    rd_reader_read_le32(ipnut->reader, &h->b_addr);
    rd_reader_read_le32(ipnut->reader, &h->b_size);
    rd_reader_read_le32(ipnut->reader, &h->s_addr);
    rd_reader_read_le32(ipnut->reader, &h->s_size);
    rd_reader_read_le32(ipnut->reader, &h->SavedSP);
    rd_reader_read_le32(ipnut->reader, &h->SavedFP);
    rd_reader_read_le32(ipnut->reader, &h->SavedGP);
    rd_reader_read_le32(ipnut->reader, &h->SavedRA);
    rd_reader_read_le32(ipnut->reader, &h->SavedS0);

    return !rd_reader_has_error(ipnut->reader) &&
           !strncmp(h->id, PSXEXE_SIGNATURE, sizeof(h->id));
}

static bool psx_load(RDLoader* ldr, const RDInput* input, RDContext* ctx) {
    PsxExeHeader* h = (PsxExeHeader*)ldr;

    if(!rd_map_segment(ctx, "RAM", PSX_USER_RAM_START, PSX_USER_RAM_END,
                       RD_SP_RWX)) {
        return false;
    }

    if(!rd_map_input_n(ctx, input->reader, PSXEXE_TEXT_OFFSET, h->t_addr,
                       h->t_size))
        return false;

    if(h->gp0) {
        rd_library_name(ctx, h->gp0, "PSX_gp0");
        rd_library_sregval(ctx, h->pc0, "$gp", h->gp0);
    }

    if(h->s_addr) rd_library_name(ctx, h->s_addr, "PSX_sp0");

    return rd_set_entry_point(ctx, h->pc0, "PSX_EntryPoint");
}

static const char* psx_get_name(const RDLoader* ldr) {
    RD_UNUSED(ldr);
    return "Sony PlayStation 1 Executable";
}

static const char* psx_get_processor(const RDLoader* ldr) {
    RD_UNUSED(ldr);
    return "mips32_le";
}

static const char* psx_get_platform(const RDLoader* ldr) {
    RD_UNUSED(ldr);
    return "psx";
}

const RDLoaderPlugin PSX_EXE = {
    .id = "psx_exe",
    .instance_size = sizeof(PsxExeHeader),
    .get_name = psx_get_name,
    .get_processor = psx_get_processor,
    .get_platform = psx_get_platform,
    .parse = psx_parse,
    .load = psx_load,
};
