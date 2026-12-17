
#pragma once

#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>

namespace ServerCore
{
    class ConnectionTable
    {
    private:
        struct ConnectionNode
        {
            std::uint64_t id;
            SOCKET socket;
            ConnectionNode* next;
        };

        mutable CRITICAL_SECTION lock;

        ConnectionNode* first;
        std::uint64_t nextId;
        std::size_t connectionCount;

        ConnectionNode* FindUnsafe(
            std::uint64_t connectionId) const;

    public:
        ConnectionTable();
        ~ConnectionTable();

        ConnectionTable(const ConnectionTable&) = delete;
        ConnectionTable& operator=(
            const ConnectionTable&) = delete;

        // Preuzima vlasnistvo nad soketom
        // samo ako vrati true.
        //
        // Soket se postavlja u nonblocking rezim.
        bool Add(
            SOCKET socket,
            std::uint64_t& connectionId);

        // Zatvara soket i uklanja konekciju.
        bool Remove(std::uint64_t connectionId);

        // Fizicko slanje kompletnog TCP okvira.
        // Koristi ga TS callback.
        bool SendFrame(
            std::uint64_t connectionId,
            const std::uint8_t* frame,
            std::size_t frameLength);

        bool IsActive(
            std::uint64_t connectionId) const;

        std::size_t GetCount() const;
    };
}
