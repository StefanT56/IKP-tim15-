
#include "SessionRegistry.h"

#include <new>

namespace ServerCore
{
    SessionRegistry::SessionNode::SessionNode(
        std::uint64_t id,
        std::uintptr_t socketHandle)
        : session(id, socketHandle),
        active(true),
        next(nullptr)
    {
    }

    SessionRegistry::SessionRegistry()
        : first(nullptr),
        totalCount(0),
        activeCount(0)
    {
        InitializeCriticalSection(&lock);
    }

    SessionRegistry::~SessionRegistry()
    {
        // Destruktor pozivati tek nakon
        // zaustavljanja TP, TR i TS niti.
        EnterCriticalSection(&lock);

        while (first != nullptr)
        {
            SessionNode* node = first;
            first = first->next;

            delete node;
        }

        totalCount = 0;
        activeCount = 0;

        LeaveCriticalSection(&lock);

        DeleteCriticalSection(&lock);
    }

    SessionRegistry::SessionNode*
        SessionRegistry::FindUnsafe(
            std::uint64_t connectionId) const
    {
        SessionNode* current = first;

        while (current != nullptr)
        {
            if (current->session.GetConnectionId()
                == connectionId)
            {
                return current;
            }

            current = current->next;
        }

        return nullptr;
    }

    bool SessionRegistry::Add(
        std::uint64_t connectionId,
        std::uintptr_t socketHandle,
        ConnectionSession*& createdSession)
    {
        createdSession = nullptr;

        if (connectionId == 0 ||
            socketHandle ==
            static_cast<std::uintptr_t>(-1))
        {
            return false;
        }

        SessionNode* node =
            new (std::nothrow) SessionNode(
                connectionId,
                socketHandle);

        if (node == nullptr)
            return false;

        EnterCriticalSection(&lock);

        // Ni zatvoreni ID ne sme biti ponovo
        // iskoriscen tokom rada servera.
        if (FindUnsafe(connectionId) != nullptr)
        {
            LeaveCriticalSection(&lock);
            delete node;
            return false;
        }

        node->next = first;
        first = node;

        ++totalCount;
        ++activeCount;

        createdSession = &node->session;

        LeaveCriticalSection(&lock);

        return true;
    }

    ConnectionSession* SessionRegistry::FindActive(
        std::uint64_t connectionId) const
    {
        if (connectionId == 0)
            return nullptr;

        EnterCriticalSection(&lock);

        SessionNode* node =
            FindUnsafe(connectionId);

        ConnectionSession* result =
            node != nullptr && node->active
            ? &node->session
            : nullptr;

        LeaveCriticalSection(&lock);

        return result;
    }

    ConnectionSession* SessionRegistry::FindAny(
        std::uint64_t connectionId) const
    {
        if (connectionId == 0)
            return nullptr;

        EnterCriticalSection(&lock);

        SessionNode* node =
            FindUnsafe(connectionId);

        ConnectionSession* result =
            node != nullptr
            ? &node->session
            : nullptr;

        LeaveCriticalSection(&lock);

        return result;
    }

    bool SessionRegistry::MarkClosed(
        std::uint64_t connectionId)
    {
        if (connectionId == 0)
            return false;

        EnterCriticalSection(&lock);

        SessionNode* node =
            FindUnsafe(connectionId);

        if (node == nullptr || !node->active)
        {
            LeaveCriticalSection(&lock);
            return false;
        }

        node->active = false;
        --activeCount;

        LeaveCriticalSection(&lock);

        return true;
    }

    bool SessionRegistry::IsActive(
        std::uint64_t connectionId) const
    {
        EnterCriticalSection(&lock);

        SessionNode* node =
            FindUnsafe(connectionId);

        bool active =
            node != nullptr && node->active;

        LeaveCriticalSection(&lock);

        return active;
    }

    bool SessionRegistry::SnapshotActiveIds(
        std::uint64_t* output,
        std::size_t capacity,
        std::size_t& written) const
    {
        written = 0;

        EnterCriticalSection(&lock);

        if (capacity < activeCount ||
            (activeCount != 0 &&
                output == nullptr))
        {
            LeaveCriticalSection(&lock);
            return false;
        }

        SessionNode* current = first;

        while (current != nullptr)
        {
            if (current->active)
            {
                output[written++] =
                    current->session.GetConnectionId();
            }

            current = current->next;
        }

        LeaveCriticalSection(&lock);

        return true;
    }

    std::size_t SessionRegistry::GetActiveCount() const
    {
        EnterCriticalSection(&lock);

        std::size_t result = activeCount;

        LeaveCriticalSection(&lock);

        return result;
    }

    std::size_t SessionRegistry::GetTotalCount() const
    {
        EnterCriticalSection(&lock);

        std::size_t result = totalCount;

        LeaveCriticalSection(&lock);

        return result;
    }
}
