#include "bplus.hpp"

#include <iostream>
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

static int checks;
static std::string phase;

static void check(bool ok, const char* msg) {
    if (!ok) {
        std::cerr << "FAIL " << phase << " " << msg << "\n";
        std::exit(1);
    }
    ++checks;
}

template <std::size_t M>
static void agree(const bplus::Tree<int, int, M>& tree, const std::map<int, int>& ref, int lo,
                  int hi) {
    tree.audit();
    check(tree.size() == ref.size(), "size");
    check(tree.empty() == ref.empty(), "empty");
    auto it = tree.begin();
    for (const auto& kv : ref) {
        check(it != tree.end(), "scan short");
        check(it.key() == kv.first && it.value() == kv.second, "scan");
        const int* p = tree.find(kv.first);
        check(p != nullptr && *p == kv.second, "find");
        ++it;
    }
    check(it == tree.end(), "scan tail");
    for (int k = lo; k <= hi; ++k) {
        auto a = tree.lower_bound(k);
        auto b = ref.lower_bound(k);
        if (b == ref.end()) {
            check(a == tree.end(), "lb end");
        } else {
            check(a != tree.end() && a.key() == b->first && a.value() == b->second, "lb");
        }
        if (!ref.count(k)) {
            check(tree.find(k) == nullptr, "miss");
        }
    }
}

template <std::size_t M>
static void scripted() {
    phase = "script " + std::to_string(M);
    bplus::Tree<int, int, M> tree;
    std::map<int, int> ref;
    agree<M>(tree, ref, 0, 0);
    for (int i = 0; i <= 200; ++i) {
        phase = "asc " + std::to_string(M) + " " + std::to_string(i);
        check(tree.insert(i, i * 3), "insert");
        check(!tree.insert(i, -1), "dup");
        check(tree.find(i) && *tree.find(i) == i * 3, "kept");
        ref[i] = i * 3;
        if (i % 25 == 0) {
            agree<M>(tree, ref, -1, 201);
        }
    }
    agree<M>(tree, ref, -1, 201);
    for (int i = 0; i <= 200; i += 2) {
        phase = "even " + std::to_string(M) + " " + std::to_string(i);
        check(tree.erase(i), "erase");
        ref.erase(i);
        tree.audit();
    }
    agree<M>(tree, ref, -1, 201);
    for (int i = 200; i >= 0; --i) {
        phase = "down " + std::to_string(M) + " " + std::to_string(i);
        bool want = ref.erase(i) > 0;
        check(tree.erase(i) == want, "erase rest");
        if (i % 40 == 0) {
            tree.audit();
        }
    }
    agree<M>(tree, ref, -1, 5);
    for (int i = 80; i >= 0; --i) {
        check(tree.insert(i, 7), "re");
        ref[i] = 7;
    }
    agree<M>(tree, ref, -1, 81);
}

template <std::size_t M>
static void fuzz(int steps, int domain, std::uint32_t seed) {
    bplus::Tree<int, int, M> tree;
    std::map<int, int> ref;
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> key(0, domain - 1);
    std::uniform_int_distribution<int> kind(0, 9);
    for (int step = 0; step < steps; ++step) {
        phase = "fuzz M=" + std::to_string(M) + " step " + std::to_string(step);
        int k = key(rng);
        int roll = kind(rng);
        if (roll < 6) {
            if (ref.count(k) == 0) {
                check(tree.insert(k, step), "ins");
                ref[k] = step;
            } else {
                check(!tree.insert(k, -step), "dup");
            }
        } else {
            bool want = ref.erase(k) > 0;
            check(tree.erase(k) == want, "del");
        }
        if (step % 50 == 0 || step + 1 == steps) {
            agree<M>(tree, ref, -1, domain);
        } else {
            tree.audit();
            check(tree.size() == ref.size(), "size");
        }
    }
    bplus::Tree<int, int, M> moved = std::move(tree);
    moved.audit();
    check(moved.size() == ref.size(), "moved");
    if (!ref.empty()) {
        int k = ref.begin()->first;
        check(moved.find(k) && *moved.find(k) == ref.begin()->second, "moved find");
    }
}

int main() {
    try {
        scripted<4>();
        scripted<5>();
        scripted<7>();
        scripted<64>();
        fuzz<4>(3000, 400, 20261119);
        fuzz<5>(1200, 300, 7);
        fuzz<7>(1200, 300, 11);
        fuzz<64>(800, 500, 99);

        phase = "string";
        bplus::Tree<std::string, int, 4> words;
        std::map<std::string, int> ref;
        for (int i = 0; i < 40; ++i) {
            std::string k(1, static_cast<char>('a' + (i % 26)));
            k += std::to_string(i / 26);
            check(words.insert(k, i), "w");
            ref[k] = i;
            words.audit();
        }
        check(words.size() == ref.size(), "w size");
        auto it = words.begin();
        for (const auto& kv : ref) {
            check(it != words.end() && it.key() == kv.first && it.value() == kv.second, "w scan");
            ++it;
        }
        check(it == words.end(), "w end");
        for (auto kv : ref) {
            check(words.erase(kv.first), "w del");
            words.audit();
        }
        check(words.empty(), "w empty");
        words.audit();
    } catch (const std::logic_error& e) {
        std::cerr << "FAIL " << phase << " audit " << e.what() << "\n";
        return 1;
    }
    std::cout << "bplus: " << checks << " checks passed\n";
    return 0;
}
