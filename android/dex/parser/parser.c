#include "dex/parser/parser.h"
#include "dex/parser/internal.h"
#include <inttypes.h>
#include <string.h>

#define DEX_HEADER_SIZE 0x70
#define DEX_ENDIAN_CONSTANT 0x12345678
#define DEX_REVERSE_ENDIAN_CONSTANT 0x78563412

#define DEX_ADLER32_START_OFFSET 12
#define DEX_SHA1_START_OFFSET 32
#define DEX_HASH_CHUNK_SIZE 4096

#define DEX_MAP_ITEM_SIZE 12 // u16 type, u16 unused, u32 size, u32 offset

static bool _dex_parser_validate_header(const DEXHeader* h) {
    if(h->header_size != DEX_HEADER_SIZE) {
        RD_LOG_FAIL("header_size %" PRIu32 " unsupported "
                    "(v041 containers are not handled)",
                    h->header_size);
        return false;
    }

    if(h->endian_tag == DEX_REVERSE_ENDIAN_CONSTANT) {
        RD_LOG_FAIL("byte-swapped files are not supported");
        return false;
    }

    if(h->endian_tag != DEX_ENDIAN_CONSTANT) {
        RD_LOG_FAIL("bad endian_tag %08" PRIx32, h->endian_tag);
        return false;
    }

    if(!h->map_off) {
        RD_LOG_FAIL("no map_list (map_off is zero)");
        return false;
    }

    if(h->map_off >= h->file_size) {
        RD_LOG_FAIL("map_off %" PRIu32 " is out of bounds", h->map_off);
        return false;
    }

    return true;
}

static bool _dex_parser_read_map(DEXParser* self) {
    DEXMap* map = &self->map;
    const DEXHeader* h = &self->header;
    map->count = 0;

    bool ok = false;
    _dex_parser_enter(self, h->map_off);

    u32 count = 0;
    if(!rd_reader_read_le32(self->reader, &count)) goto done;

    if(!count) {
        RD_LOG_FAIL("map_list is empty");
        goto done;
    }

    if(count > DEX_MAX_MAP_ITEMS) {
        RD_LOG_FAIL("map_list has %" PRIu32 " entries (max %d)", count,
                    DEX_MAX_MAP_ITEMS);
        goto done;
    }

    // the table itself must fit inside the file
    if(!_dex_parser_in(self, (u64)h->map_off + sizeof(u32),
                       (u64)count * DEX_MAP_ITEM_SIZE)) {
        RD_LOG_FAIL("map_list extends past file_size");
        goto done;
    }

    for(u32 i = 0; i < count; i++) {
        DEXMapItem* it = &map->items[i];

        rd_reader_read_le16(self->reader, &it->type);
        rd_reader_read_le16(self->reader, &it->unused);
        rd_reader_read_le32(self->reader, &it->size);
        rd_reader_read_le32(self->reader, &it->offset);

        if(rd_reader_has_error(self->reader)) {
            RD_LOG_FAIL("truncated map_list at entry %" PRIu32, i);
            goto done;
        }

        if(it->offset >= h->file_size) {
            RD_LOG_FAIL("map entry %" PRIu32 " (type %04" PRIx16
                        ") offset %" PRIu32 " is out of bounds",
                        i, it->type, it->offset);
            goto done;
        }

        if(i && it->offset <= map->items[i - 1].offset) {
            RD_LOG_FAIL("map_list is not sorted by offset at entry %" PRIu32,
                        i);
            goto done;
        }

        for(u32 j = 0; j < i; j++) {
            if(map->items[j].type == it->type) {
                RD_LOG_FAIL("duplicate map entry type %04" PRIx16, it->type);
                goto done;
            }
        }

        // the header is always at the start of the DEX
        if(it->type == DEX_TYPE_HEADER_ITEM && it->offset) {
            RD_LOG_FAIL("header_item is at %" PRIu32 ", not at 0", it->offset);
            goto done;
        }

        map->count++;
    }

    ok = true;

done:
    if(!ok) map->count = 0;
    _dex_parser_leave(self);
    return ok;
}

static void _dex_parser_build_sections(DEXParser* self) {
    const DEXMap* map = &self->map;
    self->nsections = 0;

    if(map->items[0].offset) {
        self->sections[self->nsections++] = (DEXSection){
            .type = DEX_TYPE_HEADER_ITEM,
            .offset = 0,
            .size = map->items[0].offset,
            .count = 1,
        };
    }

    for(u32 i = 0; i < map->count; i++) {
        const DEXMapItem* it = &map->items[i];

        // item sizes are counts: an extent runs to the next item's offset,
        // and the last one to file_size
        u32 end = (i + 1 < map->count) ? map->items[i + 1].offset
                                       : self->header.file_size;

        if(end <= it->offset) continue; // sortedness was checked; be safe

        self->sections[self->nsections++] = (DEXSection){
            .type = it->type,
            .offset = it->offset,
            .size = end - it->offset,
            .count = it->size,
        };
    }
}

DEXParser* dex_parser_open(RDReader* r) {
    if(!r) return NULL;

    DEXParser* self = rd_alloc0(1, sizeof(*self));
    self->reader = r;
    self->origin = (RDOffset)rd_reader_tell(r);

    rd_reader_save(r);
    self->version = dex_read_header(r, &self->header);
    rd_reader_clear_error(r);
    rd_reader_restore(r);

    if(!self->version) goto fail;
    if(!_dex_parser_validate_header(&self->header)) goto fail;
    if(!_dex_parser_read_map(self)) goto fail;

    _dex_parser_build_sections(self);

    self->raw_buf = rd_scratch_create();
    self->string_buf = rd_scratch_create();
    self->name_buf = rd_scratch_create();
    return self;

fail:
    rd_free(self);
    return NULL;
}

void dex_parser_close(DEXParser* self) {
    if(!self) return;

    rd_scratch_destroy(self->name_buf);
    rd_scratch_destroy(self->string_buf);
    rd_scratch_destroy(self->raw_buf);
    rd_free(self);
}

static void _dex_parser_hash_chunk(const RDReaderBlock* b) {
    rd_hash_update((RDHash*)b->userdata, b->data, b->length);
}

static bool _dex_parser_hash(DEXParser* self, RDHashKind kind, u32 off,
                             u8* digest, usize cap) {
    if(self->header.file_size < off) return false;

    RDHash* h = rd_hash_create(kind);
    if(!h) return false;

    u32 len = self->header.file_size - off;

    _dex_parser_enter(self, off);
    usize n = rd_reader_read_block(self->reader, len, DEX_HASH_CHUNK_SIZE,
                                   _dex_parser_hash_chunk, h);
    _dex_parser_leave(self);

    bool ok = n == len && rd_hash_final_to(h, digest, cap);
    rd_hash_destroy(h);
    return ok;
}

bool dex_parser_check_checksum(DEXParser* self) {
    u8 digest[RD_HASH_ADLER32_LENGTH];

    if(!_dex_parser_hash(self, RD_HASH_ADLER32, DEX_ADLER32_START_OFFSET,
                         digest, sizeof(digest)))
        return false;

    return rd_loadbe32(digest) == self->header.checksum;
}

bool dex_parser_check_signature(DEXParser* self) {
    u8 digest[RD_HASH_SHA1_LENGTH];

    if(!_dex_parser_hash(self, RD_HASH_SHA1, DEX_SHA1_START_OFFSET, digest,
                         sizeof(digest)))
        return false;

    return memcmp(digest, self->header.signature, sizeof(digest)) == 0;
}

const DEXMapItem* dex_parser_find_item(const DEXParser* self, u16 type) {
    for(u32 i = 0; i < self->map.count; i++) {
        if(self->map.items[i].type == type) return &self->map.items[i];
    }

    return NULL;
}

bool dex_parser_read_le32(DEXParser* self, u32 off, u32* v) {
    if(!_dex_parser_in(self, off, sizeof(u32))) return false;

    _dex_parser_enter(self, off);
    bool ok = rd_reader_read_le32(self->reader, v);
    _dex_parser_leave(self);
    return ok;
}

bool dex_parser_get_id(const DEXParser* self, DEXIdKind kind, u32 idx,
                       u32* off) {
    const DEXHeader* h = &self->header;
    u32 base, size, stride;

    switch(kind) {
        case DEX_ID_STRING:
            base = h->string_ids_off;
            size = h->string_ids_size;
            stride = DEX_STRING_ID_SIZE;
            break;

        case DEX_ID_TYPE:
            base = h->type_ids_off;
            size = h->type_ids_size;
            stride = DEX_TYPE_ID_SIZE;
            break;

        case DEX_ID_PROTO:
            base = h->proto_ids_off;
            size = h->proto_ids_size;
            stride = DEX_PROTO_ID_SIZE;
            break;

        case DEX_ID_FIELD:
            base = h->field_ids_off;
            size = h->field_ids_size;
            stride = DEX_FIELD_ID_SIZE;
            break;

        case DEX_ID_METHOD:
            base = h->method_ids_off;
            size = h->method_ids_size;
            stride = DEX_METHOD_ID_SIZE;
            break;

        case DEX_ID_CLASS_DEF:
            base = h->class_defs_off;
            size = h->class_defs_size;
            stride = DEX_CLASS_DEF_SIZE;
            break;

        // only in map_list (038+)
        case DEX_ID_CALL_SITE:
        case DEX_ID_METHOD_HANDLE: {
            u16 type = kind == DEX_ID_CALL_SITE ? DEX_TYPE_CALL_SITE_ID_ITEM
                                                : DEX_TYPE_METHOD_HANDLE_ITEM;

            const DEXMapItem* it = dex_parser_find_item(self, type);
            if(!it) return false;

            base = it->offset;
            size = it->size;
            stride = kind == DEX_ID_CALL_SITE ? DEX_CALL_SITE_ID_SIZE
                                              : DEX_METHOD_HANDLE_SIZE;
            break;
        }

        default: return false;
    }

    if(idx >= size) return false;

    u64 o = (u64)base + ((u64)idx * stride);
    if(!_dex_parser_in(self, o, stride)) return false;

    if(off) *off = (u32)o;
    return true;
}

bool dex_parser_get_class_def(DEXParser* self, u32 idx, DEXClassDef* cd) {
    u32 off;
    if(!dex_parser_get_id(self, DEX_ID_CLASS_DEF, idx, &off)) return false;

    _dex_parser_enter(self, off);
    bool ok = dex_read_class_def(self->reader, cd);
    _dex_parser_leave(self);
    return ok;
}

bool dex_parser_get_list(DEXParser* self, u32 off, u32 elem_size, DEXList* l) {
    u32 count;
    if(!dex_parser_read_le32(self, off, &count)) return false;

    u64 items = (u64)off + sizeof(u32);
    u64 bytes = (u64)count * elem_size;
    if(!_dex_parser_in(self, items, bytes)) return false;

    l->off = off;
    l->count = count;
    l->items_off = (u32)items;
    l->end = (u32)(items + bytes);
    return true;
}
