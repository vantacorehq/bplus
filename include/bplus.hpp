#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace bplus {

// In-memory B+ tree. Keys are ordered by operator<.
// Internal separators are copies of the smallest key in the right subtree:
// child i holds keys < separator i, child i+1 holds keys >= separator i.
// MaxKeys is the most keys in a node. Tests use 4 so splits happen early.
// Not thread-safe. Not stored on disk. insert and erase invalidate iterators
// and pointers returned by find.
template <typename K, typename V, std::size_t MaxKeys = 64>
class Tree {
public:
    static_assert(MaxKeys >= 4, "MaxKeys must be at least 4");
    static_assert(std::is_copy_constructible<K>::value, "key is copied into separators");
    static_assert(std::is_copy_constructible<V>::value, "value is copied on insert");
    static_assert(std::is_copy_assignable<K>::value, "key separators must be assignable");
    static_assert(std::is_move_constructible<K>::value && std::is_move_assignable<K>::value,
                  "keys must be movable");
    static_assert(std::is_move_constructible<V>::value && std::is_move_assignable<V>::value,
                  "values must be movable");
    static_assert(std::is_nothrow_move_constructible<K>::value &&
                      std::is_nothrow_move_assignable<K>::value,
                  "key moves must not throw");
    static_assert(std::is_nothrow_move_constructible<V>::value &&
                      std::is_nothrow_move_assignable<V>::value,
                  "value moves must not throw");

    class iterator;

    Tree() = default;
    Tree(const Tree&) = delete;
    Tree& operator=(const Tree&) = delete;
    Tree(Tree&& o) noexcept : root_(std::move(o.root_)), leftmost_(o.leftmost_), n_(o.n_) {
        o.leftmost_ = nullptr;
        o.n_ = 0;
    }
    Tree& operator=(Tree&& o) noexcept {
        if (this != &o) {
            root_ = std::move(o.root_);
            leftmost_ = o.leftmost_;
            n_ = o.n_;
            o.leftmost_ = nullptr;
            o.n_ = 0;
        }
        return *this;
    }
    ~Tree() = default;

    bool insert(const K& key, const V& value);
    bool erase(const K& key);
    const V* find(const K& key) const;
    bool contains(const K& key) const { return find(key) != nullptr; }
    std::size_t size() const { return n_; }
    bool empty() const { return n_ == 0; }

    iterator begin() const;
    iterator end() const;
    iterator lower_bound(const K& key) const;

    // Walks every node. Throws std::logic_error if a size or separator is wrong.
    void audit() const;

private:
    static constexpr std::size_t MAX = MaxKeys;
    static constexpr std::size_t MIN = MaxKeys / 2;

    struct Node {
        enum class Kind { Leaf, Internal } kind;
        explicit Node(Kind k) : kind(k) {}
        virtual ~Node() = default;
    };
    struct Leaf : Node {
        std::vector<K> keys;
        std::vector<V> vals;
        Leaf* next = nullptr;
        Leaf() : Node(Node::Kind::Leaf) {
            keys.reserve(MAX + 1);
            vals.reserve(MAX + 1);
        }
    };
    struct Internal : Node {
        std::vector<K> keys;
        std::vector<std::unique_ptr<Node>> children;
        Internal() : Node(Node::Kind::Internal) {
            keys.reserve(MAX + 1);
            children.reserve(MAX + 2);
        }
    };
    struct Ins {
        bool duplicate = false;
        std::optional<K> promo;
        std::unique_ptr<Node> right;
    };

    static bool less(const K& a, const K& b) { return a < b; }
    static bool eq(const K& a, const K& b) { return !less(a, b) && !less(b, a); }

    std::size_t nkeys(const Node* n) const;
    std::size_t child_index(const Internal* node, const K& key) const;
    const K& min_key(const Node* n) const;
    Ins insert_rec(Node* node, const K& key, const V& value);
    Ins split_leaf(Leaf* leaf);
    Ins split_internal(Internal* node);
    bool erase_rec(Node* node, const K& key);
    void rebalance(Internal* parent, std::size_t idx);
    void refresh_left(Internal* parent, std::size_t idx);
    bool borrow_leaf(Internal* parent, std::size_t idx);
    bool borrow_internal(Internal* parent, std::size_t idx);
    void merge_leaf_right(Internal* parent, std::size_t idx);
    void merge_leaf_left(Internal* parent, std::size_t idx);
    void merge_internal_right(Internal* parent, std::size_t idx);
    void merge_internal_left(Internal* parent, std::size_t idx);
    void audit_node(const Node* n, const K* lo, const K* hi, int depth, int& leaf_depth,
                    std::vector<const Leaf*>& leaves) const;

    std::unique_ptr<Node> root_;
    Leaf* leftmost_ = nullptr;
    std::size_t n_ = 0;

public:
    class iterator {
    public:
        const K& key() const { return leaf_->keys[i_]; }
        const V& value() const { return leaf_->vals[i_]; }
        iterator& operator++() {
            if (leaf_ == nullptr) {
                return *this;
            }
            if (++i_ >= leaf_->keys.size()) {
                leaf_ = leaf_->next;
                i_ = 0;
            }
            return *this;
        }
        bool operator==(const iterator& o) const { return leaf_ == o.leaf_ && i_ == o.i_; }
        bool operator!=(const iterator& o) const { return !(*this == o); }

    private:
        friend Tree;
        const Leaf* leaf_ = nullptr;
        std::size_t i_ = 0;
        iterator(const Leaf* leaf, std::size_t i) : leaf_(leaf), i_(i) {}
    };
};

template <typename K, typename V, std::size_t MaxKeys>
std::size_t Tree<K, V, MaxKeys>::nkeys(const Node* n) const {
    if (n->kind == Node::Kind::Leaf) {
        return static_cast<const Leaf*>(n)->keys.size();
    }
    return static_cast<const Internal*>(n)->keys.size();
}

template <typename K, typename V, std::size_t MaxKeys>
std::size_t Tree<K, V, MaxKeys>::child_index(const Internal* node, const K& key) const {
    auto it = std::upper_bound(node->keys.begin(), node->keys.end(), key);
    return static_cast<std::size_t>(it - node->keys.begin());
}

template <typename K, typename V, std::size_t MaxKeys>
const K& Tree<K, V, MaxKeys>::min_key(const Node* n) const {
    while (n->kind == Node::Kind::Internal) {
        const auto* in = static_cast<const Internal*>(n);
        if (in->children.empty()) {
            throw std::logic_error("empty internal");
        }
        n = in->children.front().get();
    }
    const auto* leaf = static_cast<const Leaf*>(n);
    if (leaf->keys.empty()) {
        throw std::logic_error("empty leaf");
    }
    return leaf->keys.front();
}

template <typename K, typename V, std::size_t MaxKeys>
bool Tree<K, V, MaxKeys>::insert(const K& key, const V& value) {
    if (!root_) {
        auto leaf = std::make_unique<Leaf>();
        leaf->keys.push_back(key);
        leaf->vals.push_back(value);
        leftmost_ = leaf.get();
        root_ = std::move(leaf);
        n_ = 1;
        return true;
    }
    Ins r = insert_rec(root_.get(), key, value);
    if (r.duplicate) {
        return false;
    }
    if (r.right) {
        auto neu = std::make_unique<Internal>();
        neu->keys.push_back(std::move(*r.promo));
        neu->children.push_back(std::move(root_));
        neu->children.push_back(std::move(r.right));
        root_ = std::move(neu);
    }
    ++n_;
    return true;
}

template <typename K, typename V, std::size_t MaxKeys>
typename Tree<K, V, MaxKeys>::Ins Tree<K, V, MaxKeys>::insert_rec(Node* node, const K& key,
                                                                   const V& value) {
    if (node->kind == Node::Kind::Leaf) {
        auto* leaf = static_cast<Leaf*>(node);
        auto it = std::lower_bound(leaf->keys.begin(), leaf->keys.end(), key);
        if (it != leaf->keys.end() && eq(*it, key)) {
            Ins dup;
            dup.duplicate = true;
            return dup;
        }
        auto i = static_cast<std::ptrdiff_t>(it - leaf->keys.begin());
        // Copy inputs before mutating either parallel vector. Node vectors are
        // pre-reserved and moves are noexcept, so the two inserts stay in sync.
        K key_copy(key);
        V value_copy(value);
        leaf->keys.insert(it, std::move(key_copy));
        leaf->vals.insert(leaf->vals.begin() + i, std::move(value_copy));
        if (leaf->keys.size() <= MAX) {
            return {};
        }
        return split_leaf(leaf);
    }
    auto* in = static_cast<Internal*>(node);
    std::size_t idx = child_index(in, key);
    Ins r = insert_rec(in->children[idx].get(), key, value);
    if (r.duplicate || !r.right) {
        return r;
    }
    in->keys.insert(in->keys.begin() + static_cast<std::ptrdiff_t>(idx), std::move(*r.promo));
    in->children.insert(in->children.begin() + static_cast<std::ptrdiff_t>(idx + 1), std::move(r.right));
    if (in->keys.size() <= MAX) {
        return {};
    }
    return split_internal(in);
}

template <typename K, typename V, std::size_t MaxKeys>
typename Tree<K, V, MaxKeys>::Ins Tree<K, V, MaxKeys>::split_leaf(Leaf* leaf) {
    std::size_t mid = leaf->keys.size() / 2;
    auto right = std::make_unique<Leaf>();
    K promo = leaf->keys[mid];
    for (std::size_t i = mid; i < leaf->keys.size(); ++i) {
        right->keys.push_back(std::move(leaf->keys[i]));
        right->vals.push_back(std::move(leaf->vals[i]));
    }
    leaf->keys.resize(mid);
    leaf->vals.resize(mid);
    right->next = leaf->next;
    leaf->next = right.get();
    Ins r;
    r.promo = std::move(promo);
    r.right = std::move(right);
    return r;
}

template <typename K, typename V, std::size_t MaxKeys>
typename Tree<K, V, MaxKeys>::Ins Tree<K, V, MaxKeys>::split_internal(Internal* node) {
    std::size_t mid = node->keys.size() / 2;
    auto right = std::make_unique<Internal>();
    K promo = std::move(node->keys[mid]);
    for (std::size_t i = mid + 1; i < node->keys.size(); ++i) {
        right->keys.push_back(std::move(node->keys[i]));
    }
    for (std::size_t i = mid + 1; i < node->children.size(); ++i) {
        right->children.push_back(std::move(node->children[i]));
    }
    node->keys.resize(mid);
    node->children.resize(mid + 1);
    Ins r;
    r.promo = std::move(promo);
    r.right = std::move(right);
    return r;
}

template <typename K, typename V, std::size_t MaxKeys>
bool Tree<K, V, MaxKeys>::erase(const K& key) {
    if (!root_) {
        return false;
    }
    if (!erase_rec(root_.get(), key)) {
        return false;
    }
    if (root_->kind == Node::Kind::Internal) {
        auto* in = static_cast<Internal*>(root_.get());
        if (in->keys.empty()) {
            std::unique_ptr<Node> only = std::move(in->children[0]);
            root_ = std::move(only);
        }
    }
    if (root_ && root_->kind == Node::Kind::Leaf &&
        static_cast<Leaf*>(root_.get())->keys.empty()) {
        root_.reset();
        leftmost_ = nullptr;
    }
    --n_;
    return true;
}

template <typename K, typename V, std::size_t MaxKeys>
bool Tree<K, V, MaxKeys>::erase_rec(Node* node, const K& key) {
    if (node->kind == Node::Kind::Leaf) {
        auto* leaf = static_cast<Leaf*>(node);
        auto it = std::lower_bound(leaf->keys.begin(), leaf->keys.end(), key);
        if (it == leaf->keys.end() || !eq(*it, key)) {
            return false;
        }
        auto i = static_cast<std::ptrdiff_t>(it - leaf->keys.begin());
        leaf->keys.erase(it);
        leaf->vals.erase(leaf->vals.begin() + i);
        return true;
    }
    auto* in = static_cast<Internal*>(node);
    std::size_t idx = child_index(in, key);
    if (!erase_rec(in->children[idx].get(), key)) {
        return false;
    }
    rebalance(in, idx);
    return true;
}

template <typename K, typename V, std::size_t MaxKeys>
void Tree<K, V, MaxKeys>::refresh_left(Internal* parent, std::size_t idx) {
    if (idx == 0) {
        return;
    }
    parent->keys[idx - 1] = min_key(parent->children[idx].get());
}

template <typename K, typename V, std::size_t MaxKeys>
void Tree<K, V, MaxKeys>::rebalance(Internal* parent, std::size_t idx) {
    Node* child = parent->children[idx].get();
    if (nkeys(child) >= MIN) {
        refresh_left(parent, idx);
        return;
    }
    // The child already lost a key, so the separator that names it may be stale.
    // Borrow and merge copy that separator. Refresh it before they read it.
    refresh_left(parent, idx);
    bool borrowed = child->kind == Node::Kind::Leaf ? borrow_leaf(parent, idx)
                                                     : borrow_internal(parent, idx);
    if (borrowed) {
        refresh_left(parent, idx);
        return;
    }
    if (idx + 1 < parent->children.size()) {
        if (child->kind == Node::Kind::Leaf) {
            merge_leaf_right(parent, idx);
        } else {
            merge_internal_right(parent, idx);
        }
        refresh_left(parent, idx);
        return;
    }
    if (child->kind == Node::Kind::Leaf) {
        merge_leaf_left(parent, idx);
    } else {
        merge_internal_left(parent, idx);
    }
}

template <typename K, typename V, std::size_t MaxKeys>
bool Tree<K, V, MaxKeys>::borrow_leaf(Internal* parent, std::size_t idx) {
    auto* node = static_cast<Leaf*>(parent->children[idx].get());
    if (idx + 1 < parent->children.size()) {
        auto* right = static_cast<Leaf*>(parent->children[idx + 1].get());
        if (right->keys.size() > MIN) {
            node->keys.push_back(std::move(right->keys.front()));
            node->vals.push_back(std::move(right->vals.front()));
            right->keys.erase(right->keys.begin());
            right->vals.erase(right->vals.begin());
            parent->keys[idx] = right->keys.front();
            return true;
        }
    }
    if (idx > 0) {
        auto* left = static_cast<Leaf*>(parent->children[idx - 1].get());
        if (left->keys.size() > MIN) {
            node->keys.insert(node->keys.begin(), std::move(left->keys.back()));
            node->vals.insert(node->vals.begin(), std::move(left->vals.back()));
            left->keys.pop_back();
            left->vals.pop_back();
            parent->keys[idx - 1] = node->keys.front();
            return true;
        }
    }
    return false;
}

template <typename K, typename V, std::size_t MaxKeys>
bool Tree<K, V, MaxKeys>::borrow_internal(Internal* parent, std::size_t idx) {
    auto* node = static_cast<Internal*>(parent->children[idx].get());
    if (idx + 1 < parent->children.size()) {
        auto* right = static_cast<Internal*>(parent->children[idx + 1].get());
        if (right->keys.size() > MIN) {
            node->keys.push_back(parent->keys[idx]);
            node->children.push_back(std::move(right->children.front()));
            parent->keys[idx] = right->keys.front();
            right->keys.erase(right->keys.begin());
            right->children.erase(right->children.begin());
            return true;
        }
    }
    if (idx > 0) {
        auto* left = static_cast<Internal*>(parent->children[idx - 1].get());
        if (left->keys.size() > MIN) {
            node->keys.insert(node->keys.begin(), parent->keys[idx - 1]);
            node->children.insert(node->children.begin(), std::move(left->children.back()));
            parent->keys[idx - 1] = left->keys.back();
            left->keys.pop_back();
            left->children.pop_back();
            return true;
        }
    }
    return false;
}

template <typename K, typename V, std::size_t MaxKeys>
void Tree<K, V, MaxKeys>::merge_leaf_right(Internal* parent, std::size_t idx) {
    auto* left = static_cast<Leaf*>(parent->children[idx].get());
    auto* right = static_cast<Leaf*>(parent->children[idx + 1].get());
    left->keys.insert(left->keys.end(), std::make_move_iterator(right->keys.begin()),
                      std::make_move_iterator(right->keys.end()));
    left->vals.insert(left->vals.end(), std::make_move_iterator(right->vals.begin()),
                      std::make_move_iterator(right->vals.end()));
    left->next = right->next;
    parent->keys.erase(parent->keys.begin() + static_cast<std::ptrdiff_t>(idx));
    parent->children.erase(parent->children.begin() + static_cast<std::ptrdiff_t>(idx + 1));
}

template <typename K, typename V, std::size_t MaxKeys>
void Tree<K, V, MaxKeys>::merge_leaf_left(Internal* parent, std::size_t idx) {
    auto* left = static_cast<Leaf*>(parent->children[idx - 1].get());
    auto* right = static_cast<Leaf*>(parent->children[idx].get());
    left->keys.insert(left->keys.end(), std::make_move_iterator(right->keys.begin()),
                      std::make_move_iterator(right->keys.end()));
    left->vals.insert(left->vals.end(), std::make_move_iterator(right->vals.begin()),
                      std::make_move_iterator(right->vals.end()));
    left->next = right->next;
    parent->keys.erase(parent->keys.begin() + static_cast<std::ptrdiff_t>(idx - 1));
    parent->children.erase(parent->children.begin() + static_cast<std::ptrdiff_t>(idx));
}

template <typename K, typename V, std::size_t MaxKeys>
void Tree<K, V, MaxKeys>::merge_internal_right(Internal* parent, std::size_t idx) {
    auto* node = static_cast<Internal*>(parent->children[idx].get());
    auto* right = static_cast<Internal*>(parent->children[idx + 1].get());
    node->keys.push_back(parent->keys[idx]);
    node->keys.insert(node->keys.end(), std::make_move_iterator(right->keys.begin()),
                      std::make_move_iterator(right->keys.end()));
    for (auto& c : right->children) {
        node->children.push_back(std::move(c));
    }
    parent->keys.erase(parent->keys.begin() + static_cast<std::ptrdiff_t>(idx));
    parent->children.erase(parent->children.begin() + static_cast<std::ptrdiff_t>(idx + 1));
}

template <typename K, typename V, std::size_t MaxKeys>
void Tree<K, V, MaxKeys>::merge_internal_left(Internal* parent, std::size_t idx) {
    auto* left = static_cast<Internal*>(parent->children[idx - 1].get());
    auto* node = static_cast<Internal*>(parent->children[idx].get());
    left->keys.push_back(parent->keys[idx - 1]);
    left->keys.insert(left->keys.end(), std::make_move_iterator(node->keys.begin()),
                      std::make_move_iterator(node->keys.end()));
    for (auto& c : node->children) {
        left->children.push_back(std::move(c));
    }
    parent->keys.erase(parent->keys.begin() + static_cast<std::ptrdiff_t>(idx - 1));
    parent->children.erase(parent->children.begin() + static_cast<std::ptrdiff_t>(idx));
}

template <typename K, typename V, std::size_t MaxKeys>
const V* Tree<K, V, MaxKeys>::find(const K& key) const {
    const Node* n = root_.get();
    if (n == nullptr) {
        return nullptr;
    }
    while (n->kind == Node::Kind::Internal) {
        const auto* in = static_cast<const Internal*>(n);
        auto it = std::upper_bound(in->keys.begin(), in->keys.end(), key);
        n = in->children[static_cast<std::size_t>(it - in->keys.begin())].get();
    }
    const auto* leaf = static_cast<const Leaf*>(n);
    auto it = std::lower_bound(leaf->keys.begin(), leaf->keys.end(), key);
    if (it == leaf->keys.end() || !eq(*it, key)) {
        return nullptr;
    }
    return &leaf->vals[static_cast<std::size_t>(it - leaf->keys.begin())];
}

template <typename K, typename V, std::size_t MaxKeys>
typename Tree<K, V, MaxKeys>::iterator Tree<K, V, MaxKeys>::end() const {
    return iterator(nullptr, 0);
}

template <typename K, typename V, std::size_t MaxKeys>
typename Tree<K, V, MaxKeys>::iterator Tree<K, V, MaxKeys>::begin() const {
    if (leftmost_ == nullptr || leftmost_->keys.empty()) {
        return end();
    }
    return iterator(leftmost_, 0);
}

template <typename K, typename V, std::size_t MaxKeys>
typename Tree<K, V, MaxKeys>::iterator Tree<K, V, MaxKeys>::lower_bound(const K& key) const {
    const Node* n = root_.get();
    if (n == nullptr) {
        return end();
    }
    while (n->kind == Node::Kind::Internal) {
        const auto* in = static_cast<const Internal*>(n);
        auto it = std::upper_bound(in->keys.begin(), in->keys.end(), key);
        n = in->children[static_cast<std::size_t>(it - in->keys.begin())].get();
    }
    const auto* leaf = static_cast<const Leaf*>(n);
    auto it = std::lower_bound(leaf->keys.begin(), leaf->keys.end(), key);
    std::size_t i = static_cast<std::size_t>(it - leaf->keys.begin());
    if (i == leaf->keys.size()) {
        leaf = leaf->next;
        i = 0;
    }
    if (leaf == nullptr) {
        return end();
    }
    return iterator(leaf, i);
}

template <typename K, typename V, std::size_t MaxKeys>
void Tree<K, V, MaxKeys>::audit() const {
    if (!root_) {
        if (leftmost_ != nullptr || n_ != 0) {
            throw std::logic_error("empty");
        }
        return;
    }
    int leaf_depth = -1;
    std::vector<const Leaf*> leaves;
    audit_node(root_.get(), nullptr, nullptr, 0, leaf_depth, leaves);
    if (leaves.empty() || leftmost_ != leaves.front()) {
        throw std::logic_error("leftmost");
    }
    const Leaf* p = leftmost_;
    std::size_t counted = 0;
    for (const Leaf* leaf : leaves) {
        if (p != leaf) {
            throw std::logic_error("chain");
        }
        counted += p->keys.size();
        p = p->next;
    }
    if (p != nullptr) {
        throw std::logic_error("chain tail");
    }
    if (counted != n_) {
        throw std::logic_error("size");
    }
}

template <typename K, typename V, std::size_t MaxKeys>
void Tree<K, V, MaxKeys>::audit_node(const Node* n, const K* lo, const K* hi, int depth,
                                     int& leaf_depth, std::vector<const Leaf*>& leaves) const {
    if (n->kind == Node::Kind::Leaf) {
        const auto* leaf = static_cast<const Leaf*>(n);
        if (leaf_depth < 0) {
            leaf_depth = depth;
        } else if (leaf_depth != depth) {
            throw std::logic_error("depth");
        }
        if (leaf->keys.size() != leaf->vals.size()) {
            throw std::logic_error("width");
        }
        if (n != root_.get()) {
            if (leaf->keys.size() < MIN || leaf->keys.size() > MAX) {
                throw std::logic_error("leaf size");
            }
        } else if (leaf->keys.size() > MAX || leaf->keys.empty()) {
            throw std::logic_error("root leaf");
        }
        for (std::size_t i = 0; i < leaf->keys.size(); ++i) {
            if (lo != nullptr && less(leaf->keys[i], *lo)) {
                throw std::logic_error("low");
            }
            if (hi != nullptr && !less(leaf->keys[i], *hi)) {
                throw std::logic_error("high");
            }
            if (i > 0 && !less(leaf->keys[i - 1], leaf->keys[i])) {
                throw std::logic_error("order");
            }
        }
        leaves.push_back(leaf);
        return;
    }
    const auto* in = static_cast<const Internal*>(n);
    if (in->children.size() != in->keys.size() + 1) {
        throw std::logic_error("children");
    }
    if (n != root_.get()) {
        if (in->keys.size() < MIN || in->keys.size() > MAX) {
            throw std::logic_error("internal size");
        }
    } else if (in->keys.empty() || in->keys.size() > MAX) {
        throw std::logic_error("root internal");
    }
    for (std::size_t i = 0; i + 1 < in->keys.size(); ++i) {
        if (!less(in->keys[i], in->keys[i + 1])) {
            throw std::logic_error("separators");
        }
    }
    for (std::size_t i = 0; i < in->keys.size(); ++i) {
        if (!eq(in->keys[i], min_key(in->children[i + 1].get()))) {
            throw std::logic_error("separator d=" + std::to_string(depth) + " i=" +
                                   std::to_string(i));
        }
    }
    for (std::size_t i = 0; i < in->children.size(); ++i) {
        const K* clo = i == 0 ? lo : &in->keys[i - 1];
        const K* chi = i + 1 == in->children.size() ? hi : &in->keys[i];
        audit_node(in->children[i].get(), clo, chi, depth + 1, leaf_depth, leaves);
    }
}

}  // namespace bplus
