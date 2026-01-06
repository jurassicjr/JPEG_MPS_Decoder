#pragma once
#include <fstream>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "domain/entities/HuffmanTree.h"

namespace Main {
    class Application {
    public:
        /**
         * @brief Entry point for the CLI application.
         *
         * Loads a JPEG image from the disk, decodes it (baseline sequential only),
         * and writes a PPM/PGM file next to the input.
         * @param filePath Path to the JPEG file
         * @param parallel_mode If true, uses CPU parallelization for decoding
         * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
         */
        int run(char *filePath, bool parallel_mode = false);

    private:
        /**
         * @brief Component parameters as defined in SOF0 and referenced by SOS.
         * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
         */
        struct FrameComponent {
            uint8_t id{};
            uint8_t horizontal_sampling{};
            uint8_t vertical_sampling{};
            uint8_t quantization_table_id{};

            uint8_t dc_huffman_table_id{};
            uint8_t ac_huffman_table_id{};
        };

        std::vector<HuffmanTree *> huffman_tables_;
        std::array<std::optional<std::array<uint16_t, 64> >, 4> quantization_tables_{};

        uint16_t width_{};
        uint16_t height_{};
        uint8_t precision_{};
        uint8_t num_components_{};

        bool progressive_{};
        uint8_t max_horizontal_sampling_{1};
        uint8_t max_vertical_sampling_{1};
        std::vector<FrameComponent> frame_components_;

        /**
         * @brief Restart interval in MCUs (DRI segment).
         *
         * When non-zero, the entropy stream contains RST0..RST7 markers at MCU boundaries.
         * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
         */
        uint16_t restart_interval_{};

        std::string input_file_path_;

        /** @brief Reads a 16-bit big-endian value from the stream.
         * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
         */
        static uint16_t read_u16_value(std::ifstream *ifs);

        /**
         * @brief Reads the JPEG segment length and returns payload length (length - 2).
         * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
         */
        static uint16_t read_segment_payload_length(std::ifstream *ifs);

        /** @brief Parses DQT and stores quantization tables by id.
         * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
         */
        void define_quantization_table(std::ifstream *ifs);

        /** @brief Parses DHT and constructs canonical Huffman decoding tables.
         * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack*/
        void decode_huffman_table(std::ifstream *ifs);

        /** @brief Parses SOF0 (baseline) and stores image dimensions and sampling factors.
         * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack

         */
        void decode_start_of_frame(std::ifstream *ifs, uint16_t marker);

        /**
         * @brief Parses SOS and decodes the entropy-coded scan into an RGB/gray image.
         *
         * Supports baseline sequential JPEG with optional restart markers.
         * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
         */
        void decode_start_of_scan(std::ifstream *ifs);

        /**
         * @brief Parallel version of decode_start_of_scan using CPU parallelization.
         *
         * Uses OpenMP to parallelize IDCT and color conversion operations.
         * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
         */
        void decode_start_of_scan_parallel(std::ifstream *ifs);

        static std::array<int16_t, 256> generate_color_conversion_tables(
            bool grayscale, std::array<int16_t, 256> &cb_to_b_delta, std::array<int16_t, 256 * 256> &cbcr_to_g_delta);

        [[nodiscard]] const HuffmanTree *find_huffman_table(uint8_t table_class, uint8_t table_id) const;

        [[nodiscard]] FrameComponent *find_frame_component(uint8_t component_id);

        [[nodiscard]] const FrameComponent *find_frame_component(uint8_t component_id) const;

        static int16_t receive_extend(BitStream &bit_stream, uint8_t size);

        void load_image(char *filePath, bool parallel_mode = false);
    };
}
