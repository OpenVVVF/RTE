#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t* buf;
    size_t cap;
    size_t len;
} ivp_c2000_builder_t;

uint16_t ivp_c2000_crc16(const uint16_t* octets, size_t len);
size_t ivp_c2000_cobs_encode(const uint16_t* input, size_t len,
                             uint16_t* output, size_t output_cap);

void ivp_c2000_define_begin(ivp_c2000_builder_t* builder,
                            uint16_t* buf, size_t cap);
bool ivp_c2000_define_add_f32(ivp_c2000_builder_t* builder, uint16_t id,
                              const char* key, size_t key_len);
bool ivp_c2000_define_add_str(ivp_c2000_builder_t* builder, uint16_t id,
                              const char* key, size_t key_len);
void ivp_c2000_data_begin(ivp_c2000_builder_t* builder,
                          uint16_t* buf, size_t cap);
bool ivp_c2000_data_add_f32(ivp_c2000_builder_t* builder,
                            uint16_t id, float value);
bool ivp_c2000_data_add_str_frag(ivp_c2000_builder_t* builder, uint16_t id,
                                 uint16_t frag_flags, const char* value,
                                 size_t value_len);

size_t ivp_c2000_packet_encode(uint16_t msg_type, uint32_t seq, uint32_t time_us,
                               const uint16_t* payload, uint16_t payload_len,
                               uint16_t* output, size_t output_cap);

#ifdef __cplusplus
}
#endif
