#pragma once
#include <cstdint>


class HuffmanTreeNode {
public:
    HuffmanTreeNode(const bool root, const bool leaf, const uint16_t value, HuffmanTreeNode *left_children,
                    HuffmanTreeNode *right_children, HuffmanTreeNode *parent) : root_(root), leaf_(leaf), value_(value),
        left_children_(left_children), right_children_(right_children), parent_(parent) {
    };

    ~HuffmanTreeNode() {
        delete left_children_;
        delete right_children_;
    }

    static HuffmanTreeNode *create_root_node();

    void insert_left_child(uint16_t value);

    void insert_right_child(uint16_t value);

    HuffmanTreeNode *get_right_level_node();

    [[nodiscard]] HuffmanTreeNode *get_left() const;

    [[nodiscard]] HuffmanTreeNode *get_right() const;

    void set_value(uint16_t value);

    [[nodiscard]] bool is_leaf() const;

    [[nodiscard]] uint16_t get_value() const;

private:
    bool root_;
    bool leaf_;
    uint16_t value_;
    HuffmanTreeNode *left_children_;
    HuffmanTreeNode *right_children_{};
    HuffmanTreeNode *parent_;
};
