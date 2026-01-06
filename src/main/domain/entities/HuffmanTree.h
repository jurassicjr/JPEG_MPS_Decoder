#ifndef MPS_JPEG_DECODER_HUFFMANTREE_H
#define MPS_JPEG_DECODER_HUFFMANTREE_H
#include <utility>
#include <unordered_map>
#include <vector>

#include "BitStream.h"
#include "HuffmanTreeNode.h"


class HuffmanTree {
public:
    /**
     * @brief Creates a Huffman table for JPEG entropy decoding.
     *
     * @param table_class 0 = DC, 1 = AC.
     * @param table_id Table identifier (typically 0 or 1).
     * @param lengths Number of codes of each length (1..16 bits).
     * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
     */
    HuffmanTree(uint8_t table_class, uint8_t table_id,
                std::array<uint8_t, 16> lengths);;

    HuffmanTree();

    ~HuffmanTree();

    void set_root(HuffmanTreeNode *root);

    void set_table_class(uint8_t table_class);

    void set_table_id(uint8_t table_id);

    void set_lengths(std::array<uint8_t, 16> lengths);

    void set_symbols(const std::vector<uint8_t> &symbols);

    [[nodiscard]] std::vector<std::vector<uint8_t> > get_symbols() const;

    [[nodiscard]] std::array<uint8_t, 16> get_lengths() const;

    [[nodiscard]] unsigned int get_code_length() const;

    /**
     * @brief Returns the table class (0 = DC, 1 = AC).
     * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
     */
    [[nodiscard]] uint8_t get_table_class() const;

    /**
     * @brief Returns the table id.
     * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
     */
    [[nodiscard]] uint8_t get_table_id() const;

    /**
     * @brief Decodes a symbol from the provided JPEG bit stream using this Huffman table.
     * @authors Alexandre Marinho de Souza Júnior, Felipe Alfredo Nack
     */
    uint8_t decode_symbol(BitStream &bit_stream) const;

    void construct_huffman_tree();

private:
    uint8_t table_class_{};
    uint8_t table_id_{};
    std::array<uint8_t, 16> lengths_{};
    unsigned int code_length_{};
    std::vector<std::vector<uint8_t> > symbols_;
    HuffmanTreeNode *root_{};
    std::unordered_map<uint32_t, uint8_t> canonical_lookup_;

    void print_three() const;

    static std::string node_label(const HuffmanTreeNode *n);

    static void print_tree_sideways(
        const HuffmanTreeNode *node,
        const std::string &prefix,
        bool is_left_child
    );
};


#endif
