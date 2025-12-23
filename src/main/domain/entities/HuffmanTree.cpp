#include "HuffmanTree.h"

#include <iomanip>
#include <iostream>
#include <ostream>
#include <sstream>

HuffmanTree::HuffmanTree(const uint8_t table_class, const uint8_t table_id,
                         const std::array<uint8_t, 16> lengths) : table_class_(table_class), table_id_(table_id),
                                                                  lengths_(lengths) {
    this->root_ = HuffmanTreeNode::create_root_node();
}

HuffmanTree::HuffmanTree() {
    this->root_ = HuffmanTreeNode::create_root_node();
}

void HuffmanTree::set_root(HuffmanTreeNode *root) {
    this->root_ = root;
}

void HuffmanTree::set_table_class(const uint8_t table_class) {
    this->table_class_ = table_class;
}

void HuffmanTree::set_table_id(const uint8_t table_id) {
    this->table_id_ = table_id;
}

void HuffmanTree::set_lengths(const std::array<uint8_t, 16> lengths) {
    this->lengths_ = lengths;
    code_length_ = 0;
    for (const auto &length: lengths) {
        code_length_ += length;
    }
}

void HuffmanTree::set_symbols(const std::vector<uint8_t> &symbols) {
    symbols_.clear();
    symbols_.reserve(16);
    size_t k = 0;
    for (int i = 0; i < 16; i++) {
        symbols_.emplace_back();
        symbols_[i].reserve(lengths_[i]);
        if (lengths_[i] != 0) {
            for (int j = 0; j < lengths_[i]; j++) {
                if (k >= symbols.size()) {
                    throw std::runtime_error("set_symbols: not enough symbols for declared lengths");
                }
                symbols_[i].push_back(symbols[k++]);
            }
        }
    }
}

std::vector<std::vector<uint8_t> > HuffmanTree::get_symbols() const {
    return symbols_;
}

std::array<uint8_t, 16> HuffmanTree::get_lengths() const {
    return lengths_;
}

unsigned int HuffmanTree::get_code_length() const {
    return code_length_;
}

void HuffmanTree::construct_huffman_tree() const {
    root_->insert_left_child(0x00);
    root_->insert_right_child(0x00);
    HuffmanTreeNode *left_most = root_->get_left();

    for (int i = 0; i < 16; i++) {
        HuffmanTreeNode *current = left_most;
        if (lengths_[i] == 0) {
            while (current != nullptr) {
                current->insert_right_child(0x00);
                current->insert_left_child(0x00);
                current = current->get_right_level_node();
            }
            left_most = left_most->get_left();
        } else {
            for (auto& symbol: symbols_[i]) {
                left_most->set_value(symbol);
                left_most = left_most->get_right_level_node();
            }
            left_most->insert_left_child(0x00);
            left_most->insert_right_child(0x00);
            current = left_most->get_right_level_node();
            left_most = left_most->get_left();
            while (current != nullptr) {
                current->insert_right_child(0x00);
                current->insert_left_child(0x00);
                current = current->get_right_level_node();
            }

        }
    }
   // this->print_three();
}


void HuffmanTree::print_three() const {
    std::cout << "\n=== Huffman Tree (sideways) ===\n";
    print_tree_sideways(root_, "", true);
    std::cout << "==============================\n\n";
}

std::string HuffmanTree::node_label(const HuffmanTreeNode *n) {
    const auto *L = n->get_left();
    const auto *R = n->get_right();
    const bool is_leaf = (L == nullptr && R == nullptr);

    std::ostringstream oss;
    if (is_leaf) {
        oss << "0x" << std::hex << std::uppercase
                << std::setw(2) << std::setfill('0')
                << static_cast<int>(n->get_value());
    } else {
        oss << "*";
    }
    return oss.str();
}

void HuffmanTree::print_tree_sideways(const HuffmanTreeNode *node, const std::string &prefix, bool is_left_child) {
    if (!node) return;

    print_tree_sideways(node->get_right(), prefix + (is_left_child ? "│   " : "    "), false);

    std::cout << prefix
            << (is_left_child ? "└── " : "┌── ")
            << node_label(node)
            << "\n";

    print_tree_sideways(node->get_left(), prefix + (is_left_child ? "    " : "│   "), true);
}
