![bplus](banner.svg)

# bplus

B+ tree in memory. Ordered keys, point lookup, range scan, delete.

Keys are ordered by `operator<`. Internal nodes store separators, not values. A separator is a copy of the smallest key in the subtree to its right: child `i` holds keys less than separator `i`, and the next child holds keys greater than or equal to it. The leaves are linked, so a range does not walk back up the tree.

```cpp
bplus::Tree<int, int> tree;          // up to 64 keys in a node
bplus::Tree<int, int, 4> small;      // the tests use a small fanout
tree.insert(10, 1);
const int* v = tree.find(10);
for (auto it = tree.lower_bound(10); it != tree.end() && it.key() < 20; ++it) {
    // it.key(), it.value()
}
```

`insert` of a key that is already present returns false and does not change the value. `erase` returns false when the key is absent. `audit` walks the tree and throws `std::logic_error` if a node has the wrong size or a separator does not match the child.

## Build

Header only. C++17. The key type must be copyable, because separators are copies. The value type must be copyable.

```
make test
```

`MaxKeys` is at least 4. A node holds at most that many keys, and every node except the root holds at least half of that. Delete borrows from a sibling or merges. Splits and merges are what the test with `MaxKeys = 4` is there to hit.

## What is not here

Not thread-safe. Not on disk. An iterator, and a pointer from `find`, is invalid after the next `insert` or `erase`. There is no custom comparator argument: `operator<` is the order. The default fanout is 64 because this is an in-memory tree, not a page cache.
