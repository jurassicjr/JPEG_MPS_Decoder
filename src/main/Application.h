#pragma once
#include <fstream>

#include "domain/entities/HuffmanTree.h"

namespace Main {
    class Application {
    public:
        int run(char *filePath);

    private:
        std::vector<HuffmanTree *> huffman_tables_;
        std::vector<std::vector<unsigned char> > quantization_tables_;

        static uint16_t get_chunk_length(std::ifstream *ifs);

        void define_quantization_table(std::ifstream *ifs);

        void decode_huffman_table(std::ifstream *ifs);

        static void decode_start_of_frame(std::ifstream *ifs);

        static void decode_start_of_scan(std::ifstream *ifs);

        void load_image(char *filePath);
    };
}
