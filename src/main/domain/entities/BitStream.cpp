#include "BitStream.h"

#include <stdexcept>

BitStream::BitStream(const std::vector<uint8_t> &data) : data_(data) {
}

uint8_t BitStream::get_bit() {
    if (eof()) {
        throw std::runtime_error("BitStream: attempted to read past end of stream");
    }
    const auto byte = data_[position_ >> 3];
    const auto bit_in_byte = static_cast<uint8_t>(7U - (position_ & 0x07U));
    const auto bit = static_cast<uint8_t>(byte >> bit_in_byte & 0x01U);
    ++position_;
    return bit;
}

uint32_t BitStream::get_bits(const uint8_t count) {
    uint32_t value = 0;
    for (uint8_t i = 0; i < count; ++i) {
        value = value << 1U | get_bit();
    }
    return value;
}

void BitStream::align_to_byte() {
    const auto mod = position_ & 0x07U;
    if (mod == 0) return;
    position_ += 8U - mod;
}

uint8_t BitStream::get_byte() {
    if (!is_byte_aligned()) {
        throw std::runtime_error("BitStream: get_byte requires byte alignment");
    }
    if (eof()) {
        throw std::runtime_error("BitStream: attempted to read past end of stream");
    }
    const auto byte = data_[position_ >> 3];
    position_ += 8U;
    return byte;
}

bool BitStream::is_byte_aligned() const {
    return (position_ & 0x07U) == 0;
}

bool BitStream::eof() const {
    return position_ >= data_.size() * 8U;
}
