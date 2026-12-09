#include <inverter_protocol/c2000_wire.h>
#include <inverter_protocol/packet_builder.h>

#include <gtest/gtest.h>

#include <cstddef>

namespace {

TEST(C2000Wire, TelemetryPacketsMatchOctetOrientedEncoder) {
    const std::uint8_t expected_payload[3] = {0x01, 0x00, 0xFE};
    const std::uint16_t c2000_payload[3] = {0x01, 0x00, 0xFE};
    std::uint8_t expected[64] = {};
    std::uint16_t actual[64] = {};
    std::size_t expected_len = 0;

    ASSERT_EQ(ivp_packet_encode(IVP_MSG_TELEMETRY_DATA, 0x0A0B0C0D, 0x01020304,
                                expected_payload, 3, expected, sizeof(expected),
                                &expected_len), IVP_OK);
    const std::size_t actual_len = ivp_c2000_packet_encode(
        IVP_MSG_TELEMETRY_DATA, 0x0A0B0C0D, 0x01020304,
        c2000_payload, 3, actual, 64);
    ASSERT_EQ(actual_len, expected_len);
    for (std::size_t i = 0; i < expected_len; ++i) {
        EXPECT_EQ(actual[i], expected[i]) << i;
    }

    std::uint8_t expected_cobs[80] = {};
    std::uint16_t actual_cobs[80] = {};
    const std::size_t expected_cobs_len = ivp_cobs_encode(
        expected, expected_len, expected_cobs, sizeof(expected_cobs));
    const std::size_t actual_cobs_len = ivp_c2000_cobs_encode(
        actual, actual_len, actual_cobs, 80);
    ASSERT_EQ(actual_cobs_len, expected_cobs_len);
    for (std::size_t i = 0; i < expected_cobs_len; ++i) {
        EXPECT_EQ(actual_cobs[i], expected_cobs[i]) << i;
    }
}

TEST(C2000Wire, DefineAndDataBuildersMatchHostBuilders) {
    std::uint8_t expected_define[64] = {};
    std::uint16_t actual_define[64] = {};
    ivp_define_builder_t expected_define_builder;
    ivp_c2000_builder_t actual_define_builder;
    ASSERT_EQ(ivp_telemetry_define_begin(&expected_define_builder,
                                         expected_define, sizeof(expected_define)), IVP_OK);
    ivp_c2000_define_begin(&actual_define_builder, actual_define, 64);
    ASSERT_EQ(ivp_telemetry_define_add_f32(&expected_define_builder, 7, "adc_a0", 6), IVP_OK);
    ASSERT_TRUE(ivp_c2000_define_add_f32(&actual_define_builder, 7, "adc_a0", 6));
    ASSERT_EQ(ivp_telemetry_define_add_str(&expected_define_builder, 8, "print", 5), IVP_OK);
    ASSERT_TRUE(ivp_c2000_define_add_str(&actual_define_builder, 8, "print", 5));
    ASSERT_EQ(actual_define_builder.len, expected_define_builder.len);
    for (std::size_t i = 0; i < expected_define_builder.len; ++i) {
        EXPECT_EQ(actual_define[i], expected_define[i]) << i;
    }

    std::uint8_t expected_data[32] = {};
    std::uint16_t actual_data[32] = {};
    ivp_data_builder_t expected_data_builder;
    ivp_c2000_builder_t actual_data_builder;
    ASSERT_EQ(ivp_telemetry_data_begin(&expected_data_builder,
                                       expected_data, sizeof(expected_data)), IVP_OK);
    ivp_c2000_data_begin(&actual_data_builder, actual_data, 32);
    ASSERT_EQ(ivp_telemetry_data_add_f32(&expected_data_builder, 7, 1.0f), IVP_OK);
    ASSERT_TRUE(ivp_c2000_data_add_f32(&actual_data_builder, 7, 1.0f));
    ASSERT_EQ(ivp_telemetry_data_add_str_frag(&expected_data_builder, 8, IVP_SF_COMPLETE,
                                              "ok", 2), IVP_OK);
    ASSERT_TRUE(ivp_c2000_data_add_str_frag(&actual_data_builder, 8, IVP_SF_COMPLETE,
                                            "ok", 2));
    ASSERT_EQ(actual_data_builder.len, expected_data_builder.len);
    for (std::size_t i = 0; i < expected_data_builder.len; ++i) {
        EXPECT_EQ(actual_data[i], expected_data[i]) << i;
    }
    EXPECT_EQ(actual_data[4], 0x00);
    EXPECT_EQ(actual_data[5], 0x00);
    EXPECT_EQ(actual_data[6], 0x80);
    EXPECT_EQ(actual_data[7], 0x3F);
}

}  // namespace
