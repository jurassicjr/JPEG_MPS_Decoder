#ifndef MPS_JPEG_DECODER_HUFFMANTREE_H
#define MPS_JPEG_DECODER_HUFFMANTREE_H
#include <utility>
#include <vector>

#include "HuffmanTreeNode.h"


class HuffmanTree {
public:
    HuffmanTree(uint8_t table_class, uint8_t table_id,
                std::array<uint8_t, 16> lengths);;

    HuffmanTree();

    void set_root(HuffmanTreeNode *root);

    void set_table_class(uint8_t table_class);

    void set_table_id(uint8_t table_id);

    void set_lengths(std::array<uint8_t, 16> lengths);

    void set_symbols(const std::vector<uint8_t> &symbols);

    [[nodiscard]] std::vector<std::vector<uint8_t> > get_symbols() const;

    [[nodiscard]] std::array<uint8_t, 16> get_lengths() const;

    [[nodiscard]] unsigned int get_code_length() const;

    void construct_huffman_tree() const;

private:
    uint8_t table_class_{};
    uint8_t table_id_{};
    std::array<uint8_t, 16> lengths_{};
    unsigned int code_length_{};
    std::vector<std::vector<uint8_t> > symbols_;
    HuffmanTreeNode *root_{};

    void print_three() const;

    static std::string node_label(const HuffmanTreeNode *n);

    static void print_tree_sideways(
        const HuffmanTreeNode *node,
        const std::string &prefix,
        bool is_left_child
    );
};


#endif
