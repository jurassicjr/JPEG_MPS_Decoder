#include "Application.h"

#include <bit>
#include <fstream>
#include <ios>
#include <iostream>
#include <map>
#include <sstream>
#include <vector>


namespace Main {
    std::map<unsigned short, std::string> marker_mapping = {
        {0xffd8, "Start of Image"},
        {0xffe0, "Application Default Header"},
        {0xffe1, "APP1"},
        {0xffe2, "APP2"},
        {0xffe3, "APP3"},
        {0xffe4, "APP4"},
        {0xffe5, "APP5"},
        {0xffe6, "APP6"},
        {0xffe7, "APP7"},
        {0xffe8, "APP8"},
        {0xffe9, "APP9"},
        {0xffea, "APP10"},
        {0xffeb, "APP11"},
        {0xffec, "APP12"},
        {0xffed, "APP13"},
        {0xffee, "APP15"},
        {0xffdb, "Quantization Table"},
        {0xffc0, "Start of Frame"},
        {0xffc2, "Start of Frame"},
        {0xffc4, "Define Huffman Table"},
        {0xffda, "Start of Scan"},
        {0xffd9, "End of Image"}
    };

    int Application::run(char *filePath) {
        load_image(&filePath[0]);
        return 0;
    }

    uint16_t Application::get_chunk_length(std::ifstream *ifs) {
        uint16_t chunk_length;
        ifs->read(reinterpret_cast<char *>(&chunk_length), sizeof(chunk_length));
        chunk_length = std::byteswap(chunk_length) - 2;
        return chunk_length;
    }

    void Application::define_quantization_table(std::ifstream *ifs) {
        const uint16_t chunk_length = get_chunk_length(ifs);
        std::vector<unsigned char> quantization_table(chunk_length);
        ifs->read(reinterpret_cast<char *>(quantization_table.data()), chunk_length - 2);
        const uint16_t precision = quantization_table[0];
        quantization_table.erase(quantization_table.begin(), quantization_table.begin() + 2);
        if (precision == 0) {
            while (quantization_table.size() >= 64) {
                quantization_tables_.emplace_back(quantization_table.begin(), quantization_table.begin() + 64);
                quantization_table.erase(quantization_table.begin(), quantization_table.begin() + 64);
            }
        } else {
            while (quantization_table.size() >= 128) {
                quantization_tables_.emplace_back(quantization_table.begin(), quantization_table.begin() + 128);
                quantization_table.erase(quantization_table.begin(), quantization_table.begin() + 128);
            }
        }
    }

    void Application::decode_huffman_table(std::ifstream *ifs) {
        const uint16_t chunk_length = get_chunk_length(ifs);
        std::vector<unsigned char> dht(chunk_length);
        ifs->read(reinterpret_cast<char *>(dht.data()), chunk_length - 2);
        size_t counter = 0;
        while (counter < chunk_length) {
            if (counter + 1 + 16 > chunk_length) break;
            const unsigned char ht_information = dht[counter++];
            const auto table_class = ht_information >> 4 & 0x0F;
            const auto table_id = ht_information & 0x0F;
            unsigned int elements_count = 0;
            std::array<uint8_t, 16> lengths{};
            for (size_t i = 0; i < 16; ++i) {
                lengths[i] = dht[counter + i];
                elements_count += lengths[i];
            }
            const auto huffman_tree_length = lengths;
            auto *huffman_tree = new HuffmanTree(table_class, table_id, huffman_tree_length);
            counter += 16;
            std::vector<uint8_t> symbols{};
            symbols.reserve(elements_count);
            for (size_t i = 0; i < elements_count; ++i) {
                symbols.push_back(dht[counter + i]);
            }
            huffman_tree->set_symbols(symbols);
            if (counter + elements_count > chunk_length) break;
            counter += elements_count;
            huffman_tree->construct_huffman_tree();
            this->huffman_tables_.push_back(huffman_tree);
        }
    }

    void Application::decode_start_of_frame(std::ifstream *ifs) {
        const uint16_t chunk_length = get_chunk_length(ifs);
        std::vector<uint8_t> sof(chunk_length);
        ifs->read(reinterpret_cast<char *>(sof.data()), chunk_length - 2);
        for (const auto &byte: sof) {
            std::cout << std::showbase << std::hex << static_cast<int>(byte) << " ";
        }
        std::cout << std::endl;
        const auto precision = sof[0];
        const auto height = std::bit_cast<uint16_t>(std::array{sof[2], sof[1]});
        const auto width = std::bit_cast<uint16_t>(std::array{sof[4], sof[3]});
        const auto number_of_components = sof[5];
        std::cout << "Precision: " << static_cast<unsigned int>(precision) << std::endl;
        std::cout << "Height: " << std::dec << static_cast<unsigned int>(height) << std::endl;
        std::cout << "Width: " << std::dec << static_cast<unsigned int>(width) << std::endl;
        std::cout << "Number of components: " << static_cast<unsigned int>(number_of_components) << std::endl;
        size_t counter = 6;
        while (counter < chunk_length) {
            const auto component_id = sof[counter++];
            const auto sampling_factors = sof[counter++];
            const auto quantization_table_number = sof[counter++];
            std::cout << "Component Id: " << std::showbase << std::hex << static_cast<unsigned int>(component_id) <<
                    std::endl;
            std::cout << "Sampling factors: " << std::showbase << std::hex << static_cast<unsigned int>(
                sampling_factors) << std::endl;
            std::cout << "Quantization table number: " << std::showbase << std::hex << static_cast<unsigned int>(
                quantization_table_number) << std::endl;
        }
        std::cout << std::endl;
    }

    void Application::decode_start_of_scan(std::ifstream *ifs) {
        const uint16_t sos_header_len = get_chunk_length(ifs);

        std::vector<uint8_t> sos_header(sos_header_len);
        if (!ifs->read(reinterpret_cast<char *>(sos_header.data()), sos_header_len)) {
            throw std::runtime_error("Failed to read SOS header payload.");
        }

        //    In entropy-coded data:
        //      - 0xFF 0x00 means literal data byte 0xFF (byte-stuffing).
        //      - 0xFF D0..D7 are restart markers (can appear inside scan), [I yet don't know what to do with them].
        //      - 0xFF <nonzero, not restart> is a real marker => scan ends.
        std::vector<uint8_t> sos_entropy;
        sos_entropy.reserve(64 * 1024);

        while (true) {
            uint8_t current = 0;
            if (!ifs->read(reinterpret_cast<char *>(&current), 1)) {
                throw std::runtime_error("Unexpected EOF while reading entropy-coded scan data.");
            }
            if (current != 0xFF) {
                sos_entropy.push_back(current);
                continue;
            }
            uint8_t next = 0;
            if (!ifs->read(reinterpret_cast<char *>(&next), 1)) {
                throw std::runtime_error("Unexpected EOF after 0xFF in entropy-coded scan data.");
            }

            while (next == 0xFF) {
                if (!ifs->read(reinterpret_cast<char *>(&next), 1)) {
                    throw std::runtime_error("Unexpected EOF while skipping 0xFF fill bytes.");
                }
            }

            if (next == 0x00) {
                sos_entropy.push_back(0xFF);
                continue;
            }

            if (next >= 0xD0 && next <= 0xD7) {
                continue;
            }

            ifs->seekg(-2, std::ios::cur);
            if (!*ifs) {
                throw std::runtime_error("Failed to seek back to marker boundary.");
            }
            break;
        }

    }

    void Application::load_image(char *filePath) {
        std::cout << filePath << std::endl;
        if (std::ifstream ifs{filePath, std::ios::binary}) {
            ifs.seekg(0);
            unsigned short marker = 0xffd8;
            while (marker != 0xffd9) {
                ifs.read(reinterpret_cast<char *>(&marker), sizeof(marker));
                marker = std::byteswap(marker);
                unsigned short chunk_length;
                switch (marker) {
                    case 0xffd8:
                        std::cout << marker_mapping[marker] << std::endl;
                        break;
                    case 0xffe0:
                    case 0xffe1:
                    case 0xffe2:
                    case 0xffe3:
                    case 0xffe4:
                    case 0xffe5:
                    case 0xffe6:
                    case 0xffe7:
                    case 0xffe8:
                    case 0xffe9:
                    case 0xffea:
                    case 0xffeb:
                    case 0xffec:
                    case 0xffed:
                    case 0xffee:
                    case 0xffef:
                        std::cout << marker_mapping[marker] << std::endl;
                        ifs.read(reinterpret_cast<char *>(&chunk_length), sizeof(chunk_length));
                        chunk_length = std::byteswap(chunk_length);
                        ifs.seekg(chunk_length - 2, std::ios::cur);
                        break;
                    case 0xffdb:
                        std::cout << marker_mapping[marker] << std::endl;
                        define_quantization_table(&ifs);
                        break;
                    case 0xffc0:
                    case 0xffc2:
                        std::cout << marker_mapping[marker] << std::endl;
                        decode_start_of_frame(&ifs);
                        break;
                    case 0xffc4:
                        std::cout << marker_mapping[marker] << std::endl;
                        decode_huffman_table(&ifs);
                        break;
                    case 0xffda:
                        std::cout << marker_mapping[marker] << std::endl;
                        decode_start_of_scan(&ifs);
                    default:
                        break;
                }
            }
        }
    }
}
