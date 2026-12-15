
#include "HashMap.h"

#include <cstring>
#include <new>

HashMap::HashMap(size_t capacity)
    : buckets(nullptr),
    bucketCount(capacity),
    elementCount(0)
{
    if (bucketCount == 0)
        return;

    buckets = new (std::nothrow) Node * [bucketCount];

    if (buckets == nullptr)
        return;

    for (size_t i = 0; i < bucketCount; i++)
        buckets[i] = nullptr;
}

HashMap::~HashMap()
{
    Clear();
    delete[] buckets;
}

// Provera da kljuc ima 1 do 64 bajta.
bool HashMap::ValidKey(const char* key) const
{
    if (key == nullptr)
        return false;

    size_t length = 0;

    while (length <= 64 && key[length] != '\0')
        length++;

    return length >= 1 && length <= 64;
}

// FNV-1a hash funkcija.
size_t HashMap::Hash(const char* key) const
{
    unsigned int hash = 2166136261u;

    while (*key != '\0')
    {
        hash ^= static_cast<unsigned char>(*key);
        hash *= 16777619u;
        key++;
    }

    return static_cast<size_t>(hash) % bucketCount;
}

// Dodavanje novog elementa.
bool HashMap::Insert(const char* key, void* value)
{
    if (!IsValid() || !ValidKey(key) || value == nullptr)
        return false;

    size_t index = Hash(key);
    Node* current = buckets[index];

    // Zabranjeni dupli kljucevi.
    while (current != nullptr)
    {
        if (std::strcmp(current->key, key) == 0)
            return false;

        current = current->next;
    }

    size_t length = std::strlen(key);

    Node* newNode = new (std::nothrow) Node;

    if (newNode == nullptr)
        return false;

    newNode->key = new (std::nothrow) char[length + 1];

    if (newNode->key == nullptr)
    {
        delete newNode;
        return false;
    }

    std::memcpy(newNode->key, key, length + 1);

    newNode->value = value;
    newNode->next = buckets[index];

    buckets[index] = newNode;
    elementCount++;

    return true;
}

// Pronalazenje elementa na osnovu kljuca.
void* HashMap::Find(const char* key) const
{
    if (!IsValid() || !ValidKey(key))
        return nullptr;

    size_t index = Hash(key);
    Node* current = buckets[index];

    while (current != nullptr)
    {
        if (std::strcmp(current->key, key) == 0)
            return current->value;

        current = current->next;
    }

    return nullptr;
}

// Uklanjanje elementa iz hash mape.
bool HashMap::Remove(const char* key)
{
    if (!IsValid() || !ValidKey(key))
        return false;

    size_t index = Hash(key);

    Node* current = buckets[index];
    Node* previous = nullptr;

    while (current != nullptr)
    {
        if (std::strcmp(current->key, key) == 0)
        {
            if (previous == nullptr)
                buckets[index] = current->next;
            else
                previous->next = current->next;

            delete[] current->key;
            delete current;

            elementCount--;
            return true;
        }

        previous = current;
        current = current->next;
    }

    return false;
}

// Provera postojanja kljuca.
bool HashMap::Contains(const char* key) const
{
    return Find(key) != nullptr;
}

size_t HashMap::Size() const
{
    return elementCount;
}

bool HashMap::IsEmpty() const
{
    return elementCount == 0;
}

bool HashMap::IsValid() const
{
    return buckets != nullptr;
}

// Uklanjanje svih elemenata.
void HashMap::Clear()
{
    if (buckets == nullptr)
        return;

    for (size_t i = 0; i < bucketCount; i++)
    {
        Node* current = buckets[i];

        while (current != nullptr)
        {
            Node* next = current->next;

            delete[] current->key;
            delete current;

            current = next;
        }

        buckets[i] = nullptr;
    }

    elementCount = 0;
}

