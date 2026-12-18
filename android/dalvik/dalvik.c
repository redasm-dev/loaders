#include "dalvik.h"
#include "dalvik/formats.h"
#include "dalvik/opcodes.h"
#include <inttypes.h>
#include <stdio.h>

#define DALVIK_MAX_REG 0xFFFF

static void _dalvik_fill_array_data(RDContext* ctx, RDAddress payload) {
    u16 ident, element_width;
    u32 size;
    if(!rd_read_le16(ctx, payload, &ident)) return;
    if(!rd_read_le16(ctx, payload + sizeof(u16), &element_width)) return;
    if(!rd_read_le32(ctx, payload + (sizeof(u16) * 2), &size)) return;

    if(ident != DALVIK_PAYLOAD_FILL_ARRAY_DATA || !element_width || !size)
        return;

    rd_library_type(ctx, payload, "DALVIK_FILL_ARRAY_DATA", 0, RD_TYPE_NONE);

    RDAddress data = payload + 8;
    const char* tname = rd_integral_from_size(element_width);
    if(tname) rd_library_type(ctx, data, tname, size, RD_TYPE_NONE);
}

static void _dalvik_switch_payload(RDContext* ctx, const RDInstruction* instr,
                                   RDAddress payload) {
    u16 ident, size;
    if(!rd_read_le16(ctx, payload, &ident)) return;
    if(!rd_read_le16(ctx, payload + sizeof(u16), &size)) return;
    if(!size) return;

    RDAddress keys = 0, targets;
    const char* tname;

    if(ident == DALVIK_PAYLOAD_PACKED_SWITCH) {
        tname = "DALVIK_PACKED_SWITCH";
        targets = payload + 8; // ident, size, first_key
    }
    else if(ident == DALVIK_PAYLOAD_SPARSE_SWITCH) {
        tname = "DALVIK_SPARSE_SWITCH";
        keys = payload + 4;
        targets = keys + ((u64)size * sizeof(u32));
    }
    else {
        return;
    }

    rd_library_type(ctx, payload, tname, 0, RD_TYPE_NONE);
    if(keys) rd_library_type(ctx, keys, "i32", size, RD_TYPE_NONE);
    rd_library_type(ctx, targets, "i32", size, RD_TYPE_NONE);

    for(u16 i = 0; i < size; i++) {
        u32 off;
        if(!rd_read_le32(ctx, targets + ((u64)i * sizeof(u32)), &off)) break;

        RDAddress dest = instr->address + ((i64)(i32)off * 2);
        rd_auto_xref_add(ctx, instr->address, dest, RD_CR_JUMP);
        rd_flow(ctx, dest); // nothing else reaches a case target
    }
}

static DalvikDex* _dalvik_open_dex(RDContext* ctx, RDAddress base) {
    DalvikDex* d = rd_alloc0(1, sizeof(*d));
    d->base = base;

    // the parser reads the context's memory, never the input
    RDReader* r = rd_get_reader(ctx);
    rd_reader_save(r);
    rd_reader_seek(r, base);

    if(!rd_reader_has_error(r)) d->parser = dex_parser_open(r);

    rd_reader_clear_error(r);
    rd_reader_restore(r);

    if(!d->parser) RD_LOG_WARN("no valid DEX at %" PRIx64, (u64)base);
    return d;
}

static const DalvikDex* _dalvik_get_dex(RDContext* ctx, Dalvik* dalvik,
                                        RDAddress address) {
    // set by the loader for every DEX; a project without it has one, at 0
    RDRegValue base = 0;
    rd_get_sregval(ctx, address, "dex", &base);

    if(dalvik->current && dalvik->current->base == base) return dalvik->current;

    for(usize i = 0; i < dalvik->count; i++) {
        if(dalvik->dex[i]->base == base) return dalvik->dex[i];
    }

    if(dalvik->count == dalvik->capacity) {
        usize cap = dalvik->capacity ? dalvik->capacity * 2 : 4;
        DalvikDex** dex = (DalvikDex**)rd_alloc0(cap, sizeof(*dex));

        for(usize i = 0; i < dalvik->count; i++)
            dex[i] = dalvik->dex[i];

        rd_free((void*)dalvik->dex);
        dalvik->dex = dex;
        dalvik->capacity = cap;
    }

    DalvikDex* d = _dalvik_open_dex(ctx, base);
    dalvik->dex[dalvik->count++] = d;
    return d;
}

static void dalvik_setup(RDContext* ctx, RDProcessor* p) {
    RD_UNUSED(p);
    rd_kb_load(ctx, "platform/android/dalvik");
}

static void dalvik_destroy(RDProcessor* p) {
    Dalvik* dalvik = (Dalvik*)p;

    for(usize i = 0; i < dalvik->count; i++) {
        dex_parser_close(dalvik->dex[i]->parser);
        rd_free(dalvik->dex[i]);
    }

    rd_free((void*)dalvik->dex);
}

static void dalvik_decode(RDContext* ctx, RDInstruction* instr,
                          RDProcessor* p) {
    Dalvik* dalvik = (Dalvik*)p;

    // index operands resolve against this instruction's own DEX
    dalvik->current = _dalvik_get_dex(ctx, dalvik, instr->address);

    u16 unit0;
    if(!rd_read_le16(ctx, instr->address, &unit0)) return;

    u8 opcode = (u8)(unit0 & 0xFF);
    if(!opcode && (unit0 >> 8)) return; // switch/array payload

    const DalvikOpcode* op = &DALVIK_OPCODES[opcode];
    if(!op->mnemonic) return;

    switch(op->format) {
        case DALVIK_FMT_10T:
            if(!dalvik_decode_10t(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_10X: break; // no operands

        case DALVIK_FMT_11N:
            if(!dalvik_decode_11n(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_11X:
            if(!dalvik_decode_11x(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_12X:
            if(!dalvik_decode_12x(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_20T:
            if(!dalvik_decode_20t(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_21C:
            if(!dalvik_decode_21c(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_21H:
            if(!dalvik_decode_21h(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_21S:
            if(!dalvik_decode_21s(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_21T:
            if(!dalvik_decode_21t(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_22B:
            if(!dalvik_decode_22b(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_22C:
            if(!dalvik_decode_22c(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_22S:
            if(!dalvik_decode_22s(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_22T:
            if(!dalvik_decode_22t(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_22X:
            if(!dalvik_decode_22x(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_23X:
            if(!dalvik_decode_23x(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_30T:
            if(!dalvik_decode_30t(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_31C:
            if(!dalvik_decode_31c(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_31I:
            if(!dalvik_decode_31i(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_31T:
            if(!dalvik_decode_31t(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_32X:
            if(!dalvik_decode_32x(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_35C:
            if(!dalvik_decode_35c(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_3RC:
            if(!dalvik_decode_3rc(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_45CC:
            if(!dalvik_decode_45cc(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_4RCC:
            if(!dalvik_decode_4rcc(ctx, instr, op, unit0, dalvik)) return;
            break;

        case DALVIK_FMT_51L:
            if(!dalvik_decode_51l(ctx, instr, op, unit0, dalvik)) return;
            break;

        default:
            // RD_LOG_WARN("unhandled format %d @ %08lx", op->format,
            //             instr->address);
            break;
    }

    instr->id = opcode;
    instr->length = dalvik_u2b(DALVIK_FORMATS[op->format].units);
    instr->mnemonic = op->mnemonic;
    instr->flow = op->flow;
}

static void dalvik_emulate(RDContext* ctx, const RDInstruction* instr,
                           RDProcessor* p) {
    RD_UNUSED(p);

    if(instr->id == DALVIK_ID_PACKED_SWITCH ||
       instr->id == DALVIK_ID_SPARSE_SWITCH) {
        rd_auto_xref_add(ctx, instr->address, instr->operands[1].addr,
                         RD_DR_ADDRESS);
        _dalvik_switch_payload(ctx, instr, instr->operands[1].addr);
    }
    else if(instr->id == DALVIK_ID_FILL_ARRAY_DATA) {
        rd_auto_xref_add(ctx, instr->address, instr->operands[1].addr,
                         RD_DR_ADDRESS);
        _dalvik_fill_array_data(ctx, instr->operands[1].addr);
    }
    else {
        rd_foreach_operand(i, op, instr) {
            if(op->kind != RD_OP_ADDR) continue;

            if(rd_instr_is_call(instr))
                rd_auto_xref_add(ctx, instr->address, op->addr, RD_CR_CALL);
            else if(rd_instr_is_jump(instr))
                rd_auto_xref_add(ctx, instr->address, op->addr, RD_CR_JUMP);
            else
                rd_auto_xref_add(ctx, instr->address, op->addr, RD_DR_ADDRESS);
        }
    }

    if(rd_instr_can_flow(instr)) rd_flow(ctx, instr->address + instr->length);
}

static bool dalvik_render_operand(RDRenderer* r, const RDInstruction* instr,
                                  int idx, RDProcessor* p) {
    RD_UNUSED(p);

    const RDOperand* op = &instr->operands[idx];

    switch(op->kind) {
        case DALVIK_OP_REGLIST: {
            rd_renderer_norm(r, "{");

            for(u16 i = 0; i < op->count; i++) {
                if(i) rd_renderer_norm(r, ",");
                rd_renderer_reg(r, dalvik_reglist_reg(op->cnst, i));
            }

            rd_renderer_norm(r, "}");
            return true;
        }

        case DALVIK_OP_REGRANGE: {
            rd_renderer_norm(r, "{");
            rd_renderer_reg(r, op->reg);

            if(op->count > 1) {
                rd_renderer_norm(r, "..");
                rd_renderer_reg(r, (op->reg + op->count - 1));
            }

            rd_renderer_norm(r, "}");
            return true;
        }

        case DALVIK_OP_INDEX: {
            rd_renderer_norm(r, dalvik_index_prefix((u8)op->userdata1));
            rd_renderer_num(r, (i64)op->cnst, 16, 4, RD_NUM_NOADDR);
            return true;
        }

        case RD_OP_CNST: {
            rd_renderer_num(r, (i64)op->cnst, 10, 0, RD_NUM_NOADDR);
            return true;
        }

        default: break;
    }

    return false;
}

static const char* dalvik_get_mnemonic(const RDInstruction* instr,
                                       RDProcessor* p) {
    RD_UNUSED(p);
    return instr->mnemonic;
}

static bool dalvik_query_reg(RDQueryReg* q, RDProcessor* p) {
    Dalvik* dalvik = (Dalvik*)p;

    switch(q->kind) {
        case RD_QUERY_REG_BY_ID: {
            if(q->id > DALVIK_MAX_REG) return false;

            snprintf(dalvik->reg_buf, sizeof(dalvik->reg_buf), "v%u",
                     (unsigned)q->id);
            q->name = dalvik->reg_buf;
            break;
        }

        case RD_QUERY_REG_BY_NAME: {
            if(!q->name || q->name[0] != 'v' || !q->name[1]) return false;

            unsigned long v = 0;

            for(const char* s = q->name + 1; *s; s++) {
                if(*s < '0' || *s > '9') return false;
                v = (v * 10) + (unsigned long)(*s - '0');
                if(v > DALVIK_MAX_REG) return false;
            }

            q->id = (RDReg)v;
            break;
        }

        default: return false;
    }

    // no sub-registers: a Dalvik register is always accessed whole
    if(q->want & RD_QUERY_REG_WANT_MASK) q->mask = rd_make_regmask(32, 0);

    // no aliases either: vN is its own root form
    if(q->want & RD_QUERY_REG_WANT_ROOT) q->root_name = q->name;

    return true;
}

const RDProcessorPlugin DALVIK = {
    .id = "android_dalvik",
    .name = "Dalvik",
    .instance_size = sizeof(Dalvik),
    .ptr_size = sizeof(u32),
    .destroy = dalvik_destroy,
    .setup = dalvik_setup,
    .get_mnemonic = dalvik_get_mnemonic,
    .query_reg = dalvik_query_reg,
    .decode = dalvik_decode,
    .emulate = dalvik_emulate,
    .render_operand = dalvik_render_operand,
};
