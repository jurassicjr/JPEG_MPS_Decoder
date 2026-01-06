#ifndef MPS_JPEG_DECODER_BITSTREAM_H
#define MPS_JPEG_DECODER_BITSTREAM_H
#include <vector>


class BitStream {
public:
    /**
     * @brief Creates stream reader for JPEG entropy-coded data a bit.
     *
     * JPEG Huffman codes are read MSB-first within each byte.
     * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
     */
    explicit BitStream(const std::vector<uint8_t> &data);

    /**
     * @brief Reads a single bit (MSB-first).
     * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
     */
    uint8_t get_bit();

    /**
     * @brief Reads the next @position count bits (MSB-first) as an unsigned integer.
     * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
     */
    uint32_t get_bits(uint8_t count);

    /**
     * @brief Aligns the internal cursor to the next byte boundary.
     *
     * Used by JPEG restart marker handling.
     * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
     */
    void align_to_byte();

    /**
     * @brief Reads the next byte.
     *
     * The stream must be byte-aligned.
     * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
     */
    uint8_t get_byte();

    /**
     * @brief Returns true if the stream is currently byte-aligned.
     * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
     */
    [[nodiscard]] bool is_byte_aligned() const;

    /**
     * @brief Returns true if there are no more bits to read.
     * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
     */
    [[nodiscard]] bool eof() const;

private:
    std::vector<uint8_t> data_;
    size_t position_{0};
};


#endif
