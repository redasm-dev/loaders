#include "file.h"
#include <inttypes.h>
#include <string.h>

#define DEX_HASH_CHUNK_SIZE 4096

#define DEX_ADLER32_START_OFFSET 12
#define DEX_SHA1_START_OFFSET 32

#define DEX_HEADER_SIZE 0x70
#define DEX_ENDIAN_CONSTANT 0x12345678
#define DEX_REVERSE_ENDIAN_CONSTANT 0x78563412

static void _dex_hash_chunk(const RDReaderBlock* b) {
    rd_hash_update((RDHash*)b->userdata, b->data, b->length);
}

static bool _dex_hash_range(RDReader* r, RDHashKind kind, u64 off, u32 len,
                            u8* digest, usize cap) {
    RDHash* h = rd_hash_create(kind);
    if(!h) return false;

    bool ok = false;
    rd_reader_save(r);
    rd_reader_seek(r, off);

    usize n_read =
        rd_reader_read_block(r, len, DEX_HASH_CHUNK_SIZE, _dex_hash_chunk, h);

    if(n_read == len) ok = rd_hash_final_to(h, digest, cap);

    rd_reader_restore(r);
    rd_hash_destroy(h);
    return ok;
}

bool dex_file_open(DEXFile* self, RDReader* r) {
    if(!self) return false;

    self->origin = (RDOffset)rd_reader_tell(r);

    self->version = dex_read_header(r, &self->header);
    if(!self->version || !dex_file_validate_header(self)) goto fail;

    self->raw_buf = rd_scratch_create();
    self->string_buf = rd_scratch_create();
    self->name_buf = rd_scratch_create();
    return true;

fail:
    *self = (DEXFile){0};
    return false;
}

void dex_file_close(DEXFile* self) {
    if(!self) return;

    rd_scratch_destroy(self->name_buf);
    rd_scratch_destroy(self->string_buf);
    rd_scratch_destroy(self->raw_buf);
    *self = (DEXFile){0};
}

bool dex_file_validate_header(const DEXFile* self) {
    const DEXHeader* h = &self->header;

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

    if(h->map_off && h->map_off >= h->file_size) {
        RD_LOG_FAIL("map_off %" PRIu32 " is out of bounds", h->map_off);
        return false;
    }

    return true;
}

bool dex_file_validate_checksum(const DEXFile* self, RDReader* r) {
    if(self->header.file_size < DEX_ADLER32_START_OFFSET) return false;

    u8 digest[RD_HASH_ADLER32_LENGTH];

    if(!_dex_hash_range(r, RD_HASH_ADLER32,
                        self->origin + DEX_ADLER32_START_OFFSET,
                        self->header.file_size - DEX_ADLER32_START_OFFSET,
                        digest, sizeof(digest)))
        return false;

    return rd_loadbe32(digest) == self->header.checksum;
}

bool dex_file_validate_signature(const DEXFile* self, RDReader* r) {
    if(self->header.file_size < DEX_SHA1_START_OFFSET) return false;

    u8 digest[RD_HASH_SHA1_LENGTH];

    if(!_dex_hash_range(r, RD_HASH_SHA1, self->origin + DEX_SHA1_START_OFFSET,
                        self->header.file_size - DEX_SHA1_START_OFFSET, digest,
                        sizeof(digest)))
        return false;

    return memcmp(digest, self->header.signature, sizeof(digest)) == 0;
}
