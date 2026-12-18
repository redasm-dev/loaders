#include "dex/parser/internal.h"
#include "dex/parser/mutf8.h"
#include "dex/parser/parser.h"
#include <inttypes.h>
#include <string.h>

#define DEX_NAME_SEP '_'
#define DEX_SHORTY_SEP '@'

static const char* _dex_primitive_name(char c) {
    switch(c) {
        case 'V': return "void";
        case 'Z': return "boolean";
        case 'B': return "byte";
        case 'S': return "short";
        case 'C': return "char";
        case 'I': return "int";
        case 'J': return "long";
        case 'F': return "float";
        case 'D': return "double";
        default: return NULL;
    }
}

static bool _dex_is_name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '$';
}

static void _dex_append_sanitized_n(RDScratchBuffer* buf, const char* s,
                                    const char* end) {
    for(; s < end; s++)
        rd_scratch_push(buf, _dex_is_name_char(*s) ? *s : DEX_NAME_SEP);
}

static void _dex_append_sanitized(RDScratchBuffer* buf, const char* s) {
    _dex_append_sanitized_n(buf, s, s + strlen(s));
}

static void _dex_append_type_name(RDScratchBuffer* buf, const char* desc) {
    usize dims = 0;

    while(*desc == '[') {
        dims++;
        desc++;
    }

    if(*desc == 'L') {
        const char* start = desc + 1;
        const char* end = strchr(start, ';');
        if(!end) end = start + strlen(start);

        // simple name only: everything after the last package separator
        const char* simple = start;

        for(const char* p = start; p < end; p++) {
            if(*p == '/') simple = p + 1;
        }

        _dex_append_sanitized_n(buf, simple, end);
    }
    else {
        const char* prim = _dex_primitive_name(*desc);

        if(prim)
            rd_scratch_puts(buf, prim);
        else
            _dex_append_sanitized(buf, desc); // unknown: keep it visible
    }

    for(usize i = 0; i < dims; i++)
        rd_scratch_puts(buf, "_arr");
}

static bool _dex_get_method_id(DEXParser* self, u32 idx, DEXMethodId* v) {
    u32 off;
    if(!dex_parser_get_id(self, DEX_ID_METHOD, idx, &off)) return false;

    _dex_parser_enter(self, off);
    bool ok = dex_read_method_id(self->reader, v);
    _dex_parser_leave(self);
    return ok;
}

static bool _dex_get_proto_id(DEXParser* self, u32 idx, DEXProtoId* v) {
    u32 off;
    if(!dex_parser_get_id(self, DEX_ID_PROTO, idx, &off)) return false;

    _dex_parser_enter(self, off);
    bool ok = dex_read_proto_id(self->reader, v);
    _dex_parser_leave(self);
    return ok;
}

static bool _dex_get_field_id(DEXParser* self, u32 idx, DEXFieldId* v) {
    u32 off;
    if(!dex_parser_get_id(self, DEX_ID_FIELD, idx, &off)) return false;

    _dex_parser_enter(self, off);
    bool ok = dex_read_field_id(self->reader, v);
    _dex_parser_leave(self);
    return ok;
}

bool dex_parser_get_string_data(DEXParser* self, u32 idx, DEXStringData* sd) {
    u32 item_off, data_off;
    if(!dex_parser_get_id(self, DEX_ID_STRING, idx, &item_off)) return false;
    if(!dex_parser_read_le32(self, item_off, &data_off)) return false;

    if(!_dex_parser_in(self, data_off, 1)) {
        RD_LOG_FAIL("string %" PRIu32 " data offset %" PRIu32
                    " is out of bounds",
                    idx, data_off);
        return false;
    }

    bool ok = false;
    _dex_parser_enter(self, data_off);

    RDULeb128 utf16size;
    if(!rd_reader_read_uleb128(self->reader, &utf16size)) goto done;

    // an implausible declared length is corruption, not a long string
    if(utf16size.value > self->header.file_size) goto done;

    /*
     * utf16_size counts UTF-16 code units, not bytes: MUTF-8 uses up to three
     * bytes per unit, so it bounds the scan rather than sizing it.
     * The terminator is what actually ends the data: MUTF-8 encodes an
     * embedded U+0000 as C0 80 precisely so a bare NUL never appears.
     */
    u64 text = (u64)data_off + utf16size.length;
    u64 maxbytes = utf16size.value * 3;
    u64 n = 0;

    while(n <= maxbytes && _dex_parser_in(self, text + n, 1)) {
        u8 b;
        if(!rd_reader_read_byte(self->reader, &b)) break; // truncated

        if(!b) {
            ok = true;
            break;
        }

        n++;
    }

    if(ok) {
        sd->item_off = item_off;
        sd->data_off = data_off;
        sd->text_off = (u32)text;
        sd->nbytes = (u32)n;
    }

done:
    _dex_parser_leave(self);
    if(!ok) RD_LOG_FAIL("string %" PRIu32 " is malformed", idx);
    return ok;
}

const char* dex_parser_get_string(DEXParser* self, u32 idx) {
    DEXStringData sd;
    if(!dex_parser_get_string_data(self, idx, &sd)) return NULL;

    rd_scratch_clear(self->raw_buf);
    rd_scratch_reserve(self->raw_buf, sd.nbytes);

    bool ok = true;
    _dex_parser_enter(self, sd.text_off);

    for(u32 i = 0; ok && i < sd.nbytes; i++) {
        u8 b;
        ok = rd_reader_read_byte(self->reader, &b);
        if(ok) rd_scratch_putchar(self->raw_buf, (char)b);
    }

    _dex_parser_leave(self);

    if(!ok || !dex_mutf8_to_utf8(self->raw_buf, self->string_buf)) {
        RD_LOG_FAIL("string %" PRIu32 " has a malformed encoding", idx);
        return NULL;
    }

    return rd_scratch_data(self->string_buf);
}

const char* dex_parser_get_type_descriptor(DEXParser* self, u32 typeidx) {
    u32 off, stridx;
    if(!dex_parser_get_id(self, DEX_ID_TYPE, typeidx, &off)) return NULL;
    if(!dex_parser_read_le32(self, off, &stridx)) return NULL;
    return dex_parser_get_string(self, stridx);
}

const char* dex_parser_get_type_name(DEXParser* self, u32 typeidx) {
    const char* desc = dex_parser_get_type_descriptor(self, typeidx);
    if(!desc) return NULL;

    rd_scratch_clear(self->name_buf);
    _dex_append_type_name(self->name_buf, desc);
    rd_scratch_push(self->name_buf, '\0');
    return rd_scratch_data(self->name_buf);
}

const char* dex_parser_get_method_name(DEXParser* self, u32 methodidx) {
    DEXMethodId mid;
    if(!_dex_get_method_id(self, methodidx, &mid)) return NULL;

    DEXProtoId pid;
    if(!_dex_get_proto_id(self, mid.proto_idx, &pid)) return NULL;

    rd_scratch_clear(self->name_buf);

    const char* cls = dex_parser_get_type_descriptor(self, mid.class_idx);
    if(!cls) return NULL;
    _dex_append_type_name(self->name_buf, cls);

    rd_scratch_push(self->name_buf, DEX_NAME_SEP);

    const char* name = dex_parser_get_string(self, mid.name_idx);
    if(!name) return NULL;
    _dex_append_sanitized(self->name_buf, name);

    rd_scratch_push(self->name_buf, DEX_SHORTY_SEP);

    const char* shorty = dex_parser_get_string(self, pid.shorty_idx);
    if(!shorty) return NULL;
    _dex_append_sanitized(self->name_buf, shorty);

    rd_scratch_push(self->name_buf, '\0');
    return rd_scratch_data(self->name_buf);
}

const char* dex_parser_get_field_name(DEXParser* self, u32 fieldidx) {
    DEXFieldId fid;
    if(!_dex_get_field_id(self, fieldidx, &fid)) return NULL;

    rd_scratch_clear(self->name_buf);

    const char* cls = dex_parser_get_type_descriptor(self, fid.class_idx);
    if(!cls) return NULL;
    _dex_append_type_name(self->name_buf, cls);

    rd_scratch_push(self->name_buf, DEX_NAME_SEP);

    const char* name = dex_parser_get_string(self, fid.name_idx);
    if(!name) return NULL;
    _dex_append_sanitized(self->name_buf, name);

    rd_scratch_push(self->name_buf, '\0');
    return rd_scratch_data(self->name_buf);
}

const char* dex_parser_get_proto_name(DEXParser* self, u32 protoidx) {
    DEXProtoId pid;
    if(!_dex_get_proto_id(self, protoidx, &pid)) return NULL;

    const char* shorty = dex_parser_get_string(self, pid.shorty_idx);
    if(!shorty) return NULL;

    rd_scratch_clear(self->name_buf);
    rd_scratch_puts(self->name_buf, "proto_");
    _dex_append_sanitized(self->name_buf, shorty);
    rd_scratch_push(self->name_buf, '\0');
    return rd_scratch_data(self->name_buf);
}
