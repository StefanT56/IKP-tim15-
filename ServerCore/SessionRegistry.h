
#pragma once

#include <windows.h>
#include <cstddef>
#include <cstdint>

#include "OperationProcessor.h"

namespace ServerCore
{
    // Cuva serverske sesije nezavisno
    // od zivotnog ciklusa TCP soketa.
    class SessionRegistry
    {
    private:
        struct SessionNode
        {
            ConnectionSession session;
            bool active;
            SessionNode* next;

            SessionNode(
                std::uint64_t id,
                std::uintptr_t socketHandle);
        };

        mutable CRITICAL_SECTION lock;

        SessionNode* first;

        std::size_t totalCount;
        std::size_t activeCount;

        SessionNode* FindUnsafe(
            std::uint64_t connectionId) const;

    public:
        SessionRegistry();
        ~SessionRegistry();

        SessionRegistry(const SessionRegistry&) = delete;
        SessionRegistry& operator=(
            const SessionRegistry&) = delete;

        // Kreira sesiju za prihvacenu konekciju.
        // connectionId mora biti jedinstven.
        bool Add(
            std::uint64_t connectionId,
            std::uintptr_t socketHandle,
            ConnectionSession*& createdSession);

        // Vraca sesiju samo ako TCP konekcija
        // jos nije oznacena kao zatvorena.
        ConnectionSession* FindActive(
            std::uint64_t connectionId) const;

        // Vraca i zatvorenu sesiju.
        // Potrebno za odjavljivanje clana.
        ConnectionSession* FindAny(
            std::uint64_t connectionId) const;

        // Oznacava konekciju kao zatvorenu.
        // Objekat sesije se NE brise odmah.
        bool MarkClosed(
            std::uint64_t connectionId);

        bool IsActive(
            std::uint64_t connectionId) const;

        // Kopira ID-jeve aktivnih konekcija.
        // Ako je bafer premali, nista ne upisuje.
        bool SnapshotActiveIds(
            std::uint64_t* output,
            std::size_t capacity,
            std::size_t& written) const;

        std::size_t GetActiveCount() const;
        std::size_t GetTotalCount() const;
    };
}
