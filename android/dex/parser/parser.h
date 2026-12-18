#pragma once

#include "dex/parser/format.h"
#include <redasm/redasm.h>

#define DEX_MAX_SECTIONS (DEX_MAX_MAP_ITEMS + 1) // + header gap

typedef enum DEXIdKind {
    DEX_ID_STRING = 0,
    DEX_ID_TYPE,
    DEX_ID_PROTO,
    DEX_ID_FIELD,
    DEX_ID_METHOD,
    DEX_ID_CLASS_DEF,
    DEX_ID_CALL_SITE,
    DEX_ID_METHOD_HANDLE,
} DEXIdKind;

typedef struct DEXSection {
    u16 type;   // DEX_TYPE_*
    u32 offset; // DEX offset
    u32 size;   // bytes
    u32 count;  // items, as declared by map_list
} DEXSection;

typedef struct DEXParser {
    RDReader* reader;
    RDOffset origin; // position of the magic in 'reader'

    u32 version;
    DEXHeader header;
    DEXMap map;

    DEXSection sections[DEX_MAX_SECTIONS];
    u32 nsections;

    RDScratchBuffer* raw_buf;
    RDScratchBuffer* string_buf;
    RDScratchBuffer* name_buf;
} DEXParser;

typedef struct DEXStringData {
    u32 item_off;
    u32 data_off;
    u32 text_off;
    u32 nbytes;
} DEXStringData;

typedef struct DEXMethod {
    u32 method_idx;
    u32 access_flags;
    u32 code_off; // 0: abstract or native
    bool is_virtual;
} DEXMethod;

typedef struct DEXMethodIterator {
    u64 next; // DEX offset of the next encoded_method
    u64 ndirect, nvirtual;
    u64 index;
    u64 method_idx;
} DEXMethodIterator;

typedef struct DEXCode {
    u32 off; // code_item
    u16 registers_size;
    u16 ins_size;
    u16 outs_size;
    u16 tries_size; // 0 if the try tables are unusable
    u32 debug_info_off;
    u32 insns_off;
    u32 insns_size; // code units
    u32 tries_off;
    u32 handlers_off; // encoded_catch_handler_list
} DEXCode;

typedef struct DEXTry {
    u32 off;       // try_item
    u32 start_off; // first protected instruction
    u16 insn_count;
    u32 handler_off; // encoded_catch_handler, 0 if none
} DEXTry;

typedef struct DEXHandler {
    u32 off; // handler instruction
    u32 type_idx;
    bool is_catch_all;
} DEXHandler;

typedef struct DEXHandlerIterator {
    u64 next;
    u32 insns_off;
    u32 insns_end;
    u64 ntyped;
    u64 index;
    bool has_catch_all;
} DEXHandlerIterator;

typedef struct DEXList {
    u32 off;
    u32 count;
    u32 items_off;
    u32 end; // first byte after the last element (unaligned)
} DEXList;

// file
DEXParser* dex_parser_open(RDReader* r);
void dex_parser_close(DEXParser* self);
bool dex_parser_check_checksum(DEXParser* self);
bool dex_parser_check_signature(DEXParser* self);
const DEXMapItem* dex_parser_find_item(const DEXParser* self, u16 type);
bool dex_parser_read_le32(DEXParser* self, u32 off, u32* v);

// ids
bool dex_parser_get_id(const DEXParser* self, DEXIdKind kind, u32 idx,
                       u32* off);
bool dex_parser_get_class_def(DEXParser* self, u32 idx, DEXClassDef* cd);

// strings and names
bool dex_parser_get_string_data(DEXParser* self, u32 idx, DEXStringData* sd);
const char* dex_parser_get_string(DEXParser* self, u32 idx);
const char* dex_parser_get_type_descriptor(DEXParser* self, u32 typeidx);
const char* dex_parser_get_type_name(DEXParser* self, u32 typeidx);
const char* dex_parser_get_method_name(DEXParser* self, u32 methodidx);
const char* dex_parser_get_field_name(DEXParser* self, u32 fieldidx);
const char* dex_parser_get_proto_name(DEXParser* self, u32 protoidx);

// code
bool dex_parser_methods_begin(DEXParser* self, u32 class_data_off,
                              DEXMethodIterator* it);
bool dex_parser_methods_next(DEXParser* self, DEXMethodIterator* it,
                             DEXMethod* m);
bool dex_parser_get_code(DEXParser* self, u32 code_off, DEXCode* c);
bool dex_parser_get_try(DEXParser* self, const DEXCode* c, u16 idx, DEXTry* t);
bool dex_parser_handlers_begin(DEXParser* self, const DEXCode* c,
                               const DEXTry* t, DEXHandlerIterator* it);
bool dex_parser_handlers_next(DEXParser* self, DEXHandlerIterator* it,
                              DEXHandler* h);

// lists
bool dex_parser_get_list(DEXParser* self, u32 off, u32 elem_size, DEXList* l);
