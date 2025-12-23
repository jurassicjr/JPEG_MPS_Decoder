#include "HuffmanTreeNode.h"

HuffmanTreeNode *HuffmanTreeNode::create_root_node() {
    return new HuffmanTreeNode{true, false, 0x00, nullptr, nullptr, nullptr};
}

void HuffmanTreeNode::insert_left_child(const uint16_t value) {
    if (!this->left_children_) {
        this->left_children_ = new HuffmanTreeNode{false, false, value, nullptr, nullptr, this};
    }
}

void HuffmanTreeNode::insert_right_child(const uint16_t value) {
    if (!right_children_) {
        this->right_children_ = new HuffmanTreeNode{false, false, value, nullptr, nullptr, this};
    }
}

HuffmanTreeNode *HuffmanTreeNode::get_right_level_node() {
    if (this->parent_ != nullptr && this->parent_->left_children_ == this) return this->parent_->right_children_;
    auto helper_node = this;
    int counter = 0;

    while (helper_node->parent_ != nullptr && helper_node->parent_->right_children_ == helper_node) {
        helper_node = helper_node->parent_;
        counter++;
    }

    if (helper_node->parent_ == nullptr)
        return nullptr;

    helper_node = helper_node->parent_->right_children_;

    while (counter > 0) {
        helper_node = helper_node->left_children_;
        counter--;
    }

    return helper_node;
}

HuffmanTreeNode *HuffmanTreeNode::get_left() const {
    return left_children_;
}

HuffmanTreeNode *HuffmanTreeNode::get_right() const {
    return right_children_;
}

void HuffmanTreeNode::set_value(const uint16_t value) {
    this->value_ = value;
    this->leaf_ = true;
}

bool HuffmanTreeNode::is_leaf() const {
    return leaf_;
}

uint16_t HuffmanTreeNode::get_value() const {
    return value_;
}
