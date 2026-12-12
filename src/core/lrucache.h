#ifndef BERRYREADER_CORE_LRUCACHE_H
#define BERRYREADER_CORE_LRUCACHE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The bounded L2 least-recently-used cache. Split from cachebudget.h so the
// accounting (cachebudget.cpp) and the container (this template) are separate responsibilities.

#include <cstddef>
#include <algorithm>
#include <list>
#include <map>
#include <utility>

#include "cachebudget.h"

namespace berryreader {
namespace core {

/**
 * Entry-count and byte bounded LRU cache whose bytes are charged to a CacheBudget category.
 *
 * - Eviction: inserting evicts the least recently used unpinned entries until the budget accepts
 *   the new bytes and the entry count is within `maxEntries`.
 * - Pinning: an entry with a pin count above zero is never evicted, replaced or erased; several
 *   holders can pin the same entry (shared reference accounting) and each must unpin once.
 * - Pointers returned by find()/insert() stay valid until that entry is evicted, replaced,
 *   erased or the cache is cleared (list nodes do not move).
 *
 * `Key` needs operator<; `Value` needs a default constructor and copy construction. Not thread
 * safe: one owner thread. The destructor gives every entry's bytes back to the budget.
 */
template <class Key, class Value>
class BoundedLru
{
public:
    /**
     * @param budget      shared tracker (not owned, must outlive the cache)
     * @param category    category the bytes are charged to
     * @param maxEntries  entry cap; 0 means the cache keeps nothing
     */
    BoundedLru(CacheBudget *budget, CacheCategory category, std::size_t maxEntries)
        : m_budget(budget), m_category(category), m_maxEntries(maxEntries), m_bytes(0),
          m_hits(0), m_misses(0), m_evictions(0) {}

    ~BoundedLru() { removeAll(); }

    /** Looks an entry up and marks it most recently used; 0 when absent (counts hit/miss). */
    Value *find(const Key &key)
    {
        typename Index::iterator it = m_index.find(key);
        if (it == m_index.end()) {
            ++m_misses;
            return 0;
        }
        ++m_hits;
        m_items.splice(m_items.begin(), m_items, it->second);
        return &m_items.front().value;
    }

    /** Looks an entry up without changing its recency or the hit counters. */
    const Value *peek(const Key &key) const
    {
        typename Index::const_iterator it = m_index.find(key);
        return it == m_index.end() ? 0 : &it->second->value;
    }

    /**
     * Stores a copy of `value`, replacing an unpinned entry with the same key.
     * @param bytes size charged to the budget (the caller's estimate of the value)
     * @return the stored value, or 0 when it cannot be kept: no entries allowed, an equal key
     *         is pinned, or the budget still refuses `bytes` after evicting every unpinned entry
     */
    Value *insert(const Key &key, const Value &value, unsigned long long bytes)
    {
        Value *slot = prepare(key, bytes);
        if (slot) {
            *slot = value;
        }
        return slot;
    }

    /**
     * Like insert() but moves the content with swap(), leaving `value` empty. Use it for big
     * containers (a laid-out window) to avoid a copy.
     */
    Value *insertSwap(const Key &key, Value &value, unsigned long long bytes)
    {
        Value *slot = prepare(key, bytes);
        if (slot) {
            using std::swap;
            swap(*slot, value);
        }
        return slot;
    }

    /** Adds one pin to an entry; false when absent. */
    bool pin(const Key &key)
    {
        typename Index::iterator it = m_index.find(key);
        if (it == m_index.end()) {
            return false;
        }
        ++it->second->pins;
        return true;
    }

    /** Removes one pin; false when absent or not pinned. */
    bool unpin(const Key &key)
    {
        typename Index::iterator it = m_index.find(key);
        if (it == m_index.end() || it->second->pins == 0) {
            return false;
        }
        --it->second->pins;
        return true;
    }

    /** Current pin count of an entry (0 when absent). */
    unsigned long pinCount(const Key &key) const
    {
        typename Index::const_iterator it = m_index.find(key);
        return it == m_index.end() ? 0UL : it->second->pins;
    }

    /** Removes an entry; false when absent or pinned. */
    bool erase(const Key &key)
    {
        typename Index::iterator it = m_index.find(key);
        if (it == m_index.end() || it->second->pins != 0) {
            return false;
        }
        removeNode(it->second);
        return true;
    }

    /**
     * Evicts least recently used unpinned entries until the cache holds at most `targetBytes`
     * (low-memory shrink). Pinned entries stay, so the result can stay above the target.
     * @return number of entries evicted
     */
    std::size_t shrinkToBytes(unsigned long long targetBytes)
    {
        std::size_t count = 0;
        while (m_bytes > targetBytes && evictOldestUnpinned()) {
            ++count;
        }
        return count;
    }

    /** Evicts every unpinned entry; returns how many. */
    std::size_t clearUnpinned() { return shrinkToBytes(0); }

    std::size_t size() const { return m_items.size(); }
    unsigned long long bytes() const { return m_bytes; }
    std::size_t maxEntries() const { return m_maxEntries; }
    unsigned long hits() const { return m_hits; }
    unsigned long misses() const { return m_misses; }
    unsigned long evictions() const { return m_evictions; }

private:
    struct Node {
        Node() : value(), bytes(0), pins(0) {}
        Key key;
        Value value;
        unsigned long long bytes;
        unsigned long pins;
    };
    typedef std::list<Node> List;
    typedef std::map<Key, typename List::iterator> Index;

    /** Makes room and links a new front node; returns its (default) value, or 0. */
    Value *prepare(const Key &key, unsigned long long bytes)
    {
        if (m_maxEntries == 0) {
            return 0;
        }
        typename Index::iterator existing = m_index.find(key);
        if (existing != m_index.end()) {
            if (existing->second->pins != 0) {
                return 0;
            }
            removeNode(existing->second);
        }
        while (m_items.size() >= m_maxEntries) {
            if (!evictOldestUnpinned()) {
                return 0;
            }
        }
        while (!m_budget->tryReserve(m_category, bytes)) {
            if (!evictOldestUnpinned()) {
                return 0;
            }
        }
        m_items.push_front(Node());
        m_items.front().key = key;
        m_items.front().bytes = bytes;
        m_index.insert(std::make_pair(key, m_items.begin()));
        m_bytes += bytes;
        return &m_items.front().value;
    }

    bool evictOldestUnpinned()
    {
        for (typename List::iterator it = m_items.end(); it != m_items.begin();) {
            --it;
            if (it->pins == 0) {
                removeNode(it);
                ++m_evictions;
                return true;
            }
        }
        return false;
    }

    void removeNode(typename List::iterator node)
    {
        m_budget->release(m_category, node->bytes);
        m_bytes -= node->bytes;
        m_index.erase(node->key);
        m_items.erase(node);
    }

    void removeAll()
    {
        m_budget->release(m_category, m_bytes);
        m_bytes = 0;
        m_index.clear();
        m_items.clear();
    }

    CacheBudget *m_budget;
    CacheCategory m_category;
    std::size_t m_maxEntries;
    unsigned long long m_bytes;
    unsigned long m_hits;
    unsigned long m_misses;
    unsigned long m_evictions;
    List m_items;
    Index m_index;
};

} // namespace core
} // namespace berryreader

#endif
