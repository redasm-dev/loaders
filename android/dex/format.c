#include "format.h"
#include <inttypes.h>
#include <string.h>

static inline u32 _dex_parse_version(const DEXHeader* hdr) {
    if(hdr->magic[7] != '\0') return 0;

    u32 v = 0;
    for(int i = 4; i < 7; i++) {
        if(hdr->magic[i] < '0' || hdr->magic[i] > '9') return 0;
        v = (v * 10) + (u32)(hdr->magic[i] - '0');
    }

    switch(v) {
        case 35:
        // case 36: (never shipped)
        case 37:
        case 38:
        case 39:
        case 40: return v;
        default: return 0;
    }
}

u32 dex_read_header(RDReader* r, DEXHeader* v) {
    if(!rd_reader_read_exact(r, &v->magic, sizeof(v->magic))) return 0;
    if(memcmp(v->magic, "dex\n", 4) != 0) return 0;

    rd_reader_read_le32(r, &v->checksum);
    rd_reader_read_exact(r, &v->signature, sizeof(v->signature));
    rd_reader_read_le32(r, &v->file_size);
    rd_reader_read_le32(r, &v->header_size);
    rd_reader_read_le32(r, &v->endian_tag);
    rd_reader_read_le32(r, &v->link_size);
    rd_reader_read_le32(r, &v->link_off);
    rd_reader_read_le32(r, &v->map_off);
    rd_reader_read_le32(r, &v->string_ids_size);
    rd_reader_read_le32(r, &v->string_ids_off);
    rd_reader_read_le32(r, &v->type_ids_size);
    rd_reader_read_le32(r, &v->type_ids_off);
    rd_reader_read_le32(r, &v->proto_ids_size);
    rd_reader_read_le32(r, &v->proto_ids_off);
    rd_reader_read_le32(r, &v->field_ids_size);
    rd_reader_read_le32(r, &v->field_ids_off);
    rd_reader_read_le32(r, &v->method_ids_size);
    rd_reader_read_le32(r, &v->method_ids_off);
    rd_reader_read_le32(r, &v->class_defs_size);
    rd_reader_read_le32(r, &v->class_defs_off);
    rd_reader_read_le32(r, &v->data_size);
    rd_reader_read_le32(r, &v->data_off);

    return !rd_reader_has_error(r) ? _dex_parse_version(v) : 0;
}

bool dex_read_string_id(RDReader* r, DEXStringId* v) {
    rd_reader_read_le32(r, &v->string_data_off);
    return !rd_reader_has_error(r);
}

bool dex_read_type_id(RDReader* r, DEXTypeId* v) {
    rd_reader_read_le32(r, &v->descriptor_idx);
    return !rd_reader_has_error(r);
}

bool dex_read_proto_id(RDReader* r, DEXProtoId* v) {
    rd_reader_read_le32(r, &v->shorty_idx);
    rd_reader_read_le32(r, &v->return_type_idx);
    rd_reader_read_le32(r, &v->parameters_off);
    return !rd_reader_has_error(r);
}

bool dex_read_field_id(RDReader* r, DEXFieldId* v) {
    rd_reader_read_le16(r, &v->class_idx);
    rd_reader_read_le16(r, &v->type_idx);
    rd_reader_read_le32(r, &v->name_idx);
    return !rd_reader_has_error(r);
}

bool dex_read_method_id(RDReader* r, DEXMethodId* v) {
    rd_reader_read_le16(r, &v->class_idx);
    rd_reader_read_le16(r, &v->proto_idx);
    rd_reader_read_le32(r, &v->name_idx);
    return !rd_reader_has_error(r);
}

bool dex_read_class_def(RDReader* r, DEXClassDef* v) {
    rd_reader_read_le32(r, &v->class_idx);
    rd_reader_read_le32(r, &v->access_flags);
    rd_reader_read_le32(r, &v->superclass_idx);
    rd_reader_read_le32(r, &v->interfaces_off);
    rd_reader_read_le32(r, &v->source_file_idx);
    rd_reader_read_le32(r, &v->annotations_off);
    rd_reader_read_le32(r, &v->class_data_off);
    rd_reader_read_le32(r, &v->static_values_off);
    return !rd_reader_has_error(r);
}
