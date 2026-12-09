#include "inverter_protocol/c2000_wire.h"

#define IVP_C2000_MAGIC 0x544C4D31UL
#define IVP_C2000_VERSION 1U
#define IVP_C2000_HEADER_SIZE 16U
#define IVP_C2000_VT_F32 1U
#define IVP_C2000_VT_STR 2U
#define IVP_C2000_VT_STR_FRAG 3U

static void write_u16le(uint16_t* output, uint16_t value) {
    output[0] = value & 0xFFU;
    output[1] = (value >> 8) & 0xFFU;
}

static void write_u32le(uint16_t* output, uint32_t value) {
    output[0] = value & 0xFFU;
    output[1] = (value >> 8) & 0xFFU;
    output[2] = (value >> 16) & 0xFFU;
    output[3] = (value >> 24) & 0xFFU;
}

static void write_f32le(uint16_t* output, float value) {
    union {
        float f32;
        uint32_t u32;
    } bits;
    bits.f32 = value;
    write_u32le(output, bits.u32);
}

static bool append_octet(ivp_c2000_builder_t* builder, uint16_t value) {
    if (!builder || builder->len >= builder->cap) return false;
    builder->buf[builder->len++] = value & 0xFFU;
    return true;
}

static bool append_data(ivp_c2000_builder_t* builder,
                        const char* data, size_t len) {
    size_t i;
    if (!builder || len > builder->cap - builder->len) return false;
    for (i = 0; i < len; ++i) {
        builder->buf[builder->len++] = ((uint16_t)data[i]) & 0xFFU;
    }
    return true;
}

uint16_t ivp_c2000_crc16(const uint16_t* octets, size_t len) {
    uint16_t crc = 0xFFFFU;
    size_t i;
    uint16_t bit;
    for (i = 0; i < len; ++i) {
        crc ^= (octets[i] & 0xFFU) << 8;
        for (bit = 0; bit < 8U; ++bit) {
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U)
                                  : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

size_t ivp_c2000_cobs_encode(const uint16_t* input, size_t len,
                             uint16_t* output, size_t output_cap) {
    size_t read_index = 0;
    size_t write_index = 1;
    size_t code_index = 0;
    uint16_t code = 1;
    if (!input || !output || output_cap == 0) return 0;

    while (read_index < len) {
        if ((input[read_index] & 0xFFU) == 0) {
            if (write_index >= output_cap) return 0;
            output[code_index] = code;
            code = 1;
            code_index = write_index++;
            ++read_index;
            continue;
        }
        if (write_index >= output_cap) return 0;
        output[write_index++] = input[read_index++] & 0xFFU;
        if (++code == 0xFFU) {
            if (write_index >= output_cap) return 0;
            output[code_index] = code;
            code = 1;
            code_index = write_index++;
        }
    }
    if (code_index >= output_cap) return 0;
    output[code_index] = code;
    return write_index;
}

static void builder_begin(ivp_c2000_builder_t* builder,
                          uint16_t* buf, size_t cap) {
    builder->buf = buf;
    builder->cap = cap;
    builder->len = cap > 0 ? 1U : 0U;
    if (cap > 0) buf[0] = 0;
}

void ivp_c2000_define_begin(ivp_c2000_builder_t* builder,
                            uint16_t* buf, size_t cap) {
    builder_begin(builder, buf, cap);
}

static bool define_add(ivp_c2000_builder_t* builder, uint16_t id,
                       uint16_t type, const char* key, size_t key_len) {
    if (!builder || !key || key_len > 32U || builder->buf[0] == 0xFFU ||
        builder->cap - builder->len < key_len + 4U) return false;
    write_u16le(builder->buf + builder->len, id);
    builder->len += 2;
    append_octet(builder, type);
    append_octet(builder, (uint16_t)key_len);
    append_data(builder, key, key_len);
    ++builder->buf[0];
    return true;
}

bool ivp_c2000_define_add_f32(ivp_c2000_builder_t* builder, uint16_t id,
                              const char* key, size_t key_len) {
    return define_add(builder, id, IVP_C2000_VT_F32, key, key_len);
}

bool ivp_c2000_define_add_str(ivp_c2000_builder_t* builder, uint16_t id,
                              const char* key, size_t key_len) {
    return define_add(builder, id, IVP_C2000_VT_STR, key, key_len);
}

void ivp_c2000_data_begin(ivp_c2000_builder_t* builder,
                          uint16_t* buf, size_t cap) {
    builder_begin(builder, buf, cap);
}

bool ivp_c2000_data_add_f32(ivp_c2000_builder_t* builder,
                            uint16_t id, float value) {
    if (!builder || builder->buf[0] == 0xFFU ||
        builder->cap - builder->len < 7U) return false;
    write_u16le(builder->buf + builder->len, id);
    builder->len += 2;
    append_octet(builder, IVP_C2000_VT_F32);
    write_f32le(builder->buf + builder->len, value);
    builder->len += 4;
    ++builder->buf[0];
    return true;
}

bool ivp_c2000_data_add_str_frag(ivp_c2000_builder_t* builder, uint16_t id,
                                 uint16_t frag_flags, const char* value,
                                 size_t value_len) {
    if (!builder || (!value && value_len > 0) || value_len > 48U ||
        builder->buf[0] == 0xFFU || builder->cap - builder->len < value_len + 5U)
        return false;
    write_u16le(builder->buf + builder->len, id);
    builder->len += 2;
    append_octet(builder, IVP_C2000_VT_STR_FRAG);
    append_octet(builder, frag_flags);
    append_octet(builder, (uint16_t)value_len);
    append_data(builder, value, value_len);
    ++builder->buf[0];
    return true;
}

size_t ivp_c2000_packet_encode(uint16_t msg_type, uint32_t seq, uint32_t time_us,
                               const uint16_t* payload, uint16_t payload_len,
                               uint16_t* output, size_t output_cap) {
    size_t i;
    uint16_t crc;
    const size_t needed = IVP_C2000_HEADER_SIZE + (size_t)payload_len + 2U;
    if (!output || (payload_len > 0 && !payload) || output_cap < needed) return 0;

    write_u32le(output, IVP_C2000_MAGIC);
    output[4] = IVP_C2000_VERSION;
    output[5] = msg_type & 0xFFU;
    write_u16le(output + 6, payload_len);
    write_u32le(output + 8, seq);
    write_u32le(output + 12, time_us);
    for (i = 0; i < payload_len; ++i) output[16 + i] = payload[i] & 0xFFU;
    crc = ivp_c2000_crc16(output, IVP_C2000_HEADER_SIZE + payload_len);
    write_u16le(output + IVP_C2000_HEADER_SIZE + payload_len, crc);
    return needed;
}
