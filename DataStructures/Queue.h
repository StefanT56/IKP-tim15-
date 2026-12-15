
#pragma once

#include <cstddef>

class Queue
{
private:
    struct Node
    {
        void* data;
        Node* next;
    };

    Node* head;
    Node* tail;
    size_t count;

public:
    Queue();
    ~Queue();

    Queue(const Queue&) = delete;
    Queue& operator=(const Queue&) = delete;

    bool Enqueue(void* data);
    bool Dequeue(void*& data);
    bool Peek(void*& data) const;

    bool IsEmpty() const;
    size_t Size() const;
    void Clear();
};
