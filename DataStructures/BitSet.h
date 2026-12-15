
#pragma once

#include <cstddef>
#include <cstdint>

class BitSet
{
private:
    static const size_t MAX_TERMS = 1000;
    static const size_t WORD_COUNT = 16;

    uint64_t bits[WORD_COUNT];
    size_t termCount;
    size_t selectedCount;

public:
    explicit BitSet(size_t terms = 1000);

    bool Set(size_t termId);
    bool Remove(size_t termId);
    bool Contains(size_t termId) const;

    size_t Count() const;
    bool IsEmpty() const;
    bool IsValid() const;

    void Clear();
};

