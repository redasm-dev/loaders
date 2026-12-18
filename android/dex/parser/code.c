#include "dex/parser/internal.h"
#include "dex/parser/parser.h"
#include <inttypes.h>

#define DEX_CODE_ITEM_HEADER_SIZE 16
#define DEX_TRY_ITEM_SIZE 8

static bool _dex_skip_fields(RDReader* r, u64 count) {
    for(u64 i = 0; i < count; i++) {
        RDULeb128 diff, flags;

        if(!rd_reader_read_uleb128(r, &diff) ||
           !rd_reader_read_uleb128(r, &flags))
            return false;
    }

    return true;
}

bool dex_parser_methods_begin(DEXParser* self, u32 class_data_off,
                              DEXMethodIterator* it) {
    *it = (DEXMethodIterator){0};
    if(!_dex_parser_in(self, class_data_off, 1)) return false;

    bool ok = false;
    RDReader* r = self->reader;
    _dex_parser_enter(self, class_data_off);

    RDULeb128 nstatic, ninstance, ndirect, nvirtual;

    if(!rd_reader_read_uleb128(r, &nstatic) ||
       !rd_reader_read_uleb128(r, &ninstance) ||
       !rd_reader_read_uleb128(r, &ndirect) ||
       !rd_reader_read_uleb128(r, &nvirtual)) {
        RD_LOG_WARN("truncated class_data_item at %" PRIu32, class_data_off);
        goto done;
    }

    // a corrupt count must not turn into a long walk over garbage
    if(nstatic.value + ninstance.value > self->header.field_ids_size ||
       ndirect.value + nvirtual.value > self->header.method_ids_size) {
        RD_LOG_WARN("class_data_item at %" PRIu32
                    " declares implausible counts",
                    class_data_off);
        goto done;
    }

    // fields are not described (yet): skip to the methods
    if(!_dex_skip_fields(r, nstatic.value) ||
       !_dex_skip_fields(r, ninstance.value)) {
        RD_LOG_WARN("truncated encoded_field list at %" PRIu32,
                    class_data_off);
        goto done;
    }

    it->next = _dex_parser_pos(self);
    it->ndirect = ndirect.value;
    it->nvirtual = nvirtual.value;
    ok = true;

done:
    _dex_parser_leave(self);
    return ok;
}

bool dex_parser_methods_next(DEXParser* self, DEXMethodIterator* it,
                             DEXMethod* m) {
    u64 total = it->ndirect + it->nvirtual;
    if(it->index >= total) return false;

    // method_idx is delta-encoded, and restarts with each list
    if(it->index == it->ndirect) it->method_idx = 0;

    if(!_dex_parser_in(self, it->next, 1)) goto stop;

    RDULeb128 diff, flags, codeoff;
    RDReader* r = self->reader;

    _dex_parser_enter(self, it->next);

    bool ok = rd_reader_read_uleb128(r, &diff) &&
              rd_reader_read_uleb128(r, &flags) &&
              rd_reader_read_uleb128(r, &codeoff);

    u64 next = _dex_parser_pos(self);
    _dex_parser_leave(self);

    if(!ok) {
        RD_LOG_WARN("truncated encoded_method at %" PRIu64, it->next);
        goto stop;
    }

    it->method_idx += diff.value;

    if(it->method_idx >= self->header.method_ids_size) {
        RD_LOG_WARN("encoded_method index %" PRIu64 " out of range",
                    it->method_idx);
        goto stop;
    }

    if(flags.value > UINT32_MAX || codeoff.value > UINT32_MAX) {
        RD_LOG_WARN("encoded_method at %" PRIu64 " is implausible", it->next);
        goto stop;
    }

    m->method_idx = (u32)it->method_idx;
    m->access_flags = (u32)flags.value;
    m->code_off = (u32)codeoff.value;
    m->is_virtual = it->index >= it->ndirect;

    it->next = next;
    it->index++;
    return true;

stop:
    it->index = total; // a broken stream cannot be resynchronized
    return false;
}

bool dex_parser_get_code(DEXParser* self, u32 code_off, DEXCode* c) {
    *c = (DEXCode){0};
    if(!code_off) return false;

    if(!_dex_parser_in(self, code_off, DEX_CODE_ITEM_HEADER_SIZE)) {
        RD_LOG_WARN("code_item at %" PRIu32 " is out of bounds", code_off);
        return false;
    }

    RDReader* r = self->reader;
    _dex_parser_enter(self, code_off);

    rd_reader_read_le16(r, &c->registers_size);
    rd_reader_read_le16(r, &c->ins_size);
    rd_reader_read_le16(r, &c->outs_size);
    rd_reader_read_le16(r, &c->tries_size);
    rd_reader_read_le32(r, &c->debug_info_off);
    rd_reader_read_le32(r, &c->insns_size);

    bool ok = !rd_reader_has_error(r);
    _dex_parser_leave(self);

    if(!ok) {
        RD_LOG_WARN("truncated code_item at %" PRIu32, code_off);
        return false;
    }

    u64 insns = (u64)code_off + DEX_CODE_ITEM_HEADER_SIZE;
    u64 bytes = (u64)c->insns_size * 2;

    if(!c->insns_size || !_dex_parser_in(self, insns, bytes)) {
        RD_LOG_WARN("code_item at %" PRIu32 " has an invalid insns range",
                    code_off);
        return false;
    }

    c->off = code_off;
    c->insns_off = (u32)insns;

    if(c->tries_size) {
        u64 tries = rd_align_up(insns + bytes, sizeof(u32));
        u64 handlers = tries + ((u64)c->tries_size * DEX_TRY_ITEM_SIZE);

        // the code is still usable without its try tables
        if(_dex_parser_in(self, handlers, 1)) {
            c->tries_off = (u32)tries;
            c->handlers_off = (u32)handlers;
        }
        else {
            RD_LOG_WARN("code_item at %" PRIu32 " has try tables past file_size",
                        code_off);
            c->tries_size = 0;
        }
    }

    return true;
}

bool dex_parser_get_try(DEXParser* self, const DEXCode* c, u16 idx,
                        DEXTry* t) {
    if(idx >= c->tries_size) return false;

    u32 off = c->tries_off + ((u32)idx * DEX_TRY_ITEM_SIZE);
    u32 start_addr;
    u16 insn_count, handler_off;

    RDReader* r = self->reader;
    _dex_parser_enter(self, off);
    rd_reader_read_le32(r, &start_addr);
    rd_reader_read_le16(r, &insn_count);
    rd_reader_read_le16(r, &handler_off);
    bool ok = !rd_reader_has_error(r);
    _dex_parser_leave(self);

    if(!ok) return false;

    // start_addr and insn_count are in code units, from insns
    if((u64)start_addr + insn_count > c->insns_size) {
        RD_LOG_WARN("try_item at %" PRIu32 " exceeds its code", off);
        return false;
    }

    t->off = off;
    t->start_off = c->insns_off + (start_addr * 2);
    t->insn_count = insn_count;

    /*
     * handler_off is a byte offset from the start of the handler list, whose
     * first bytes hold the list size: a real handler never starts at 0.
     */
    t->handler_off = 0;

    if(handler_off) {
        u64 h = (u64)c->handlers_off + handler_off;
        if(_dex_parser_in(self, h, 1)) t->handler_off = (u32)h;
    }

    return true;
}

bool dex_parser_handlers_begin(DEXParser* self, const DEXCode* c,
                               const DEXTry* t, DEXHandlerIterator* it) {
    *it = (DEXHandlerIterator){0};
    if(!t->handler_off) return false;

    _dex_parser_enter(self, t->handler_off);

    RDSLeb128 size;
    bool ok = rd_reader_read_sleb128(self->reader, &size);
    u64 next = _dex_parser_pos(self);

    _dex_parser_leave(self);
    if(!ok) return false;

    // size <= 0: abs(size) typed handlers followed by a catch-all
    u64 ntyped = size.value < 0 ? (u64)(-size.value) : (u64)size.value;

    // each pair takes at least two bytes
    if(ntyped > self->header.file_size / 2) {
        RD_LOG_WARN("encoded_catch_handler at %" PRIu32 " is implausible",
                    t->handler_off);
        return false;
    }

    it->next = next;
    it->insns_off = c->insns_off;
    it->insns_end = c->insns_off + (c->insns_size * 2);
    it->ntyped = ntyped;
    it->has_catch_all = size.value <= 0;
    return true;
}

bool dex_parser_handlers_next(DEXParser* self, DEXHandlerIterator* it,
                              DEXHandler* h) {
    u64 total = it->ntyped + (it->has_catch_all ? 1 : 0);
    if(it->index >= total) return false;

    bool is_catch_all = it->index >= it->ntyped;
    if(!_dex_parser_in(self, it->next, 1)) goto stop;

    RDULeb128 typeidx = {0}, addr;
    RDReader* r = self->reader;

    _dex_parser_enter(self, it->next);

    bool ok = (is_catch_all || rd_reader_read_uleb128(r, &typeidx)) &&
              rd_reader_read_uleb128(r, &addr);

    u64 next = _dex_parser_pos(self);
    _dex_parser_leave(self);

    if(!ok || typeidx.value > UINT32_MAX) goto stop;

    // addr is in code units, from insns
    u64 off = (u64)it->insns_off + (addr.value * 2);

    if(addr.value > UINT32_MAX || off >= it->insns_end) {
        RD_LOG_WARN("catch handler outside its code at %" PRIu64, it->next);
        goto stop;
    }

    h->off = (u32)off;
    h->type_idx = (u32)typeidx.value;
    h->is_catch_all = is_catch_all;

    it->next = next;
    it->index++;
    return true;

stop:
    it->index = total;
    return false;
}
