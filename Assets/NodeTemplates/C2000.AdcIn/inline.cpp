Raw = static_cast<float>(platform_c2000_adc_read(static_cast<uint16_t>(Module), static_cast<uint16_t>(Channel)));
Normalized = platform_c2000_adc_read_normalized(static_cast<uint16_t>(Module), static_cast<uint16_t>(Channel));
