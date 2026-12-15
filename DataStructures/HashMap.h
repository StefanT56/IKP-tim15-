
#pragma once

#include <cstddef>

class HashMap
{
private:
    struct Node
    {
        char* key;
        void* value;
        Node* next;
    };

    Node** buckets;
    size_t bucketCount;
    size_t elementCount;

    bool ValidKey(const char* key) const;
    size_t Hash(const char* key) const;

public:
    explicit HashMap(size_t capacity = 257);
    ~HashMap();

    HashMap(const HashMap&) = delete;
    HashMap& operator=(const HashMap&) = delete;

    bool Insert(const char* key, void* value);
    void* Find(const char* key) const;
    bool Remove(const char* key);
    bool Contains(const char* key) const;

    size_t Size() const;
    bool IsEmpty() const;
    bool IsValid() const;

    void Clear();
};

