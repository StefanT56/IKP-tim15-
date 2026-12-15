
#include "Queue.h"
#include <new>

Queue::Queue()
    : head(nullptr), tail(nullptr), count(0)
{
}

Queue::~Queue()
{
    Clear();
}

bool Queue::Enqueue(void* data)
{
    if (data == nullptr)
        return false;

    Node* node = new (std::nothrow) Node{ data, nullptr };

    if (node == nullptr)
        return false;

    if (tail == nullptr)
    {
        head = node;
        tail = node;
    }
    else
    {
        tail->next = node;
        tail = node;
    }

    count++;
    return true;
}

bool Queue::Dequeue(void*& data)
{
    if (head == nullptr)
        return false;

    Node* oldHead = head;
    data = oldHead->data;

    head = head->next;

    if (head == nullptr)
        tail = nullptr;

    delete oldHead;
    count--;

    return true;
}

bool Queue::Peek(void*& data) const
{
    if (head == nullptr)
        return false;

    data = head->data;
    return true;
}

bool Queue::IsEmpty() const
{
    return head == nullptr;
}

size_t Queue::Size() const
{
    return count;
}

void Queue::Clear()
{
    while (head != nullptr)
    {
        Node* temp = head;
        head = head->next;
        delete temp;
    }

    tail = nullptr;
    count = 0;
}
