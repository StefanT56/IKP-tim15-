
#include "ConnectionTable.h"
#include "Protocol.h"

#include <new>

#pragma comment(lib, "Ws2_32.lib")

namespace ServerCore
{
    ConnectionTable::ConnectionTable()
        : first(nullptr),
        nextId(1),
        connectionCount(0)
    {
        InitializeCriticalSection(&lock);
    }

    ConnectionTable::~ConnectionTable()
    {
        EnterCriticalSection(&lock);

        while (first != nullptr)
        {
            ConnectionNode* node = first;
            first = first->next;

            shutdown(node->socket, SD_BOTH);
            closesocket(node->socket);

            delete node;
        }

        connectionCount = 0;

        LeaveCriticalSection(&lock);
        DeleteCriticalSection(&lock);
    }

    ConnectionTable::ConnectionNode*
        ConnectionTable::FindUnsafe(
            std::uint64_t connectionId) const
    {
        ConnectionNode* current = first;

        while (current != nullptr)
        {
            if (current->id == connectionId)
                return current;

            current = current->next;
        }

        return nullptr;
    }

    bool ConnectionTable::Add(
        SOCKET socket,
        std::uint64_t& connectionId)
    {
        connectionId = 0;

        if (socket == INVALID_SOCKET)
            return false;

        ConnectionNode* node =
            new (std::nothrow) ConnectionNode{};

        if (node == nullptr)
            return false;

        // TCP prijemni sloj vec radi
        // sa neblokirajucim soketima.
        // Obezbedjujemo isti rezim i ovde.
        u_long nonblocking = 1;

        if (ioctlsocket(
            socket,
            FIONBIO,
            &nonblocking) == SOCKET_ERROR)
        {
            delete node;
            return false;
        }

        EnterCriticalSection(&lock);

        // Jedinstveni ID ne sme biti nula.
        // Posle iscrpljivanja ID prostora
        // odbijamo novu konekciju.
        if (nextId == 0)
        {
            LeaveCriticalSection(&lock);
            delete node;
            return false;
        }

        node->id = nextId++;
        node->socket = socket;

        node->next = first;
        first = node;

        ++connectionCount;

        connectionId = node->id;

        LeaveCriticalSection(&lock);

        return true;
    }

    bool ConnectionTable::Remove(
        std::uint64_t connectionId)
    {
        if (connectionId == 0)
            return false;

        EnterCriticalSection(&lock);

        ConnectionNode** link = &first;

        while (*link != nullptr &&
            (*link)->id != connectionId)
        {
            link = &(*link)->next;
        }

        if (*link == nullptr)
        {
            LeaveCriticalSection(&lock);
            return false;
        }

        ConnectionNode* node = *link;
        *link = node->next;

        // Isti lock koristi SendFrame().
        // Soket se zato ne moze zatvoriti
        // usred slanja iz druge niti.
        shutdown(node->socket, SD_BOTH);
        closesocket(node->socket);

        --connectionCount;

        LeaveCriticalSection(&lock);

        delete node;
        return true;
    }

    bool ConnectionTable::SendFrame(
        std::uint64_t connectionId,
        const std::uint8_t* frame,
        std::size_t frameLength)
    {
        if (connectionId == 0 ||
            frame == nullptr ||
            frameLength < Protocol::HEADER_SIZE ||
            frameLength > Protocol::MAX_MESSAGE_SIZE)
        {
            return false;
        }

        Protocol::Header header{};
        const std::uint8_t* payload = nullptr;
        std::size_t consumed = 0;

        // Saljemo samo jedan kompletan
        // i ispravan binarni okvir.
        if (Protocol::ReadFrame(
            frame,
            frameLength,
            header,
            payload,
            consumed)
            != Protocol::FrameResult::COMPLETE ||
            consumed != frameLength)
        {
            return false;
        }

        EnterCriticalSection(&lock);

        ConnectionNode* node =
            FindUnsafe(connectionId);

        if (node == nullptr)
        {
            LeaveCriticalSection(&lock);
            return false;
        }

        SOCKET socket = node->socket;
        std::size_t sent = 0;

        // Maksimalno jedna sekunda po okviru.
        // Nonblocking send ne moze zauvek
        // zadrzati TS nit.
        const ULONGLONG start = GetTickCount64();
        constexpr ULONGLONG SEND_TIMEOUT_MS = 1000;

        bool success = true;

        while (sent < frameLength)
        {
            if (GetTickCount64() - start >=
                SEND_TIMEOUT_MS)
            {
                success = false;
                break;
            }

            int remaining = static_cast<int>(
                frameLength - sent);

            int result = send(
                socket,
                reinterpret_cast<const char*>(
                    frame + sent),
                remaining,
                0);

            if (result > 0)
            {
                sent += static_cast<std::size_t>(
                    result);

                continue;
            }

            if (result == 0)
            {
                success = false;
                break;
            }

            int error = WSAGetLastError();

            if (error == WSAEINTR)
                continue;

            if (error != WSAEWOULDBLOCK)
            {
                success = false;
                break;
            }

            // Soket trenutno nije spreman
            // za pisanje. Cekamo najvise 100 ms
            // pre ponovnog pokusaja.
            fd_set writeSet;
            FD_ZERO(&writeSet);
            FD_SET(socket, &writeSet);

            timeval timeout{};
            timeout.tv_sec = 0;
            timeout.tv_usec = 100000;

            int ready = select(
                0,
                nullptr,
                &writeSet,
                nullptr,
                &timeout);

            if (ready == SOCKET_ERROR)
            {
                success = false;
                break;
            }
        }

        LeaveCriticalSection(&lock);

        return success && sent == frameLength;
    }

    bool ConnectionTable::IsActive(
        std::uint64_t connectionId) const
    {
        EnterCriticalSection(&lock);

        bool active =
            connectionId != 0 &&
            FindUnsafe(connectionId) != nullptr;

        LeaveCriticalSection(&lock);

        return active;
    }

    std::size_t ConnectionTable::GetCount() const
    {
        EnterCriticalSection(&lock);

        std::size_t count = connectionCount;

        LeaveCriticalSection(&lock);

        return count;
    }
}
