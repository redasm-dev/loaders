#pragma once

#include "dex/parser/parser.h"

// [off, off + len) lies inside the DEX
static inline bool _dex_parser_in(const DEXParser* p, u64 off, u64 len) {
    u64 fsize = p->header.file_size;
    return off <= fsize && len <= fsize - off;
}

// every read is enter -> read -> leave: the caller's cursor is untouched and
// a failed read does not poison the next one
static inline void _dex_parser_enter(const DEXParser* p, u64 off) {
    rd_reader_save(p->reader);
    rd_reader_seek(p->reader, p->origin + off);
}

static inline u64 _dex_parser_pos(const DEXParser* p) {
    return rd_reader_tell(p->reader) - p->origin;
}

static inline void _dex_parser_leave(const DEXParser* p) {
    rd_reader_clear_error(p->reader);
    rd_reader_restore(p->reader);
}
