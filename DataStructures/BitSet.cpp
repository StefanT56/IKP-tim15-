
#include "BitSet.h"

BitSet::BitSet(size_t terms)
    : termCount(terms), selectedCount(0)
{
    for (size_t i = 0; i < WORD_COUNT; i++)
        bits[i] = 0;
}

bool BitSet::IsValid() const
{
    return termCount >= 1 && termCount <= MAX_TERMS;
}

bool BitSet::Set(size_t termId)
{
    if (!IsValid() || termId >= termCount)
        return false;

    size_t word = termId / 64;
    size_t bit = termId % 64;

    uint64_t mask = uint64_t(1) << bit;

    if ((bits[word] & mask) == 0)
    {
        bits[word] |= mask;
        selectedCount++;
    }

    return true;
}

bool BitSet::Remove(size_t termId)
{
    if (!IsValid() || termId >= termCount)
        return false;

    size_t word = termId / 64;
    size_t bit = termId % 64;

    uint64_t mask = uint64_t(1) << bit;

    if ((bits[word] & mask) != 0)
    {
        bits[word] &= ~mask;
        selectedCount--;
    }

    return true;
}

bool BitSet::Contains(size_t termId) const
{
    if (!IsValid() || termId >= termCount)
        return false;

    size_t word = termId / 64;
    size_t bit = termId % 64;

    return (bits[word] & (uint64_t(1) << bit)) != 0;
}

size_t BitSet::Count() const
{
    return selectedCount;
}

bool BitSet::IsEmpty() const
{
    return selectedCount == 0;
}

void BitSet::Clear()
{
    for (size_t i = 0; i < WORD_COUNT; i++)
        bits[i] = 0;

    selectedCount = 0;
}
