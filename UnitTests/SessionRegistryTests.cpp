
#include "SessionRegistry.h"

#include <windows.h>
#include <process.h>
#include <cstdio>
#include <cstdint>

namespace
{
    int sessionFailures = 0;

    void CheckSession(
        bool condition,
        const char* description)
    {
        std::printf("[%s] %s\n",
            condition ? "PASS" : "FAIL",
            description);

        if (!condition)
            ++sessionFailures;
    }

    bool ContainsId(
        const std::uint64_t* ids,
        std::size_t count,
        std::uint64_t wanted)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            if (ids[i] == wanted)
                return true;
        }

        return false;
    }

    struct ProducerArgs
    {
        ServerCore::SessionRegistry* registry;
        std::uint64_t firstId;
        bool success;
    };

    unsigned __stdcall AddSessionsThread(
        void* argument)
    {
        ProducerArgs* args =
            static_cast<ProducerArgs*>(argument);

        args->success = true;

        for (std::uint64_t i = 0; i < 100; ++i)
        {
            std::uint64_t id = args->firstId + i;

            ServerCore::ConnectionSession* session =
                nullptr;

            if (!args->registry->Add(
                id,
                static_cast<std::uintptr_t>(
                    id + 10000),
                session) ||
                session == nullptr ||
                session->GetConnectionId() != id)
            {
                args->success = false;
                break;
            }

            // Zatvaramo svaku drugu konekciju.
            if (i % 2 == 0)
            {
                if (!args->registry->MarkClosed(id))
                {
                    args->success = false;
                    break;
                }
            }
        }

        return 0;
    }

    void TestSessionLifecycle()
    {
        using namespace ServerCore;

        SessionRegistry registry;

        CheckSession(
            registry.GetActiveCount() == 0 &&
            registry.GetTotalCount() == 0,
            "Pocetno nema registrovanih sesija");

        ConnectionSession* created = nullptr;

        CheckSession(
            !registry.Add(0, 100, created) &&
            created == nullptr,
            "Nulti connectionId odbijen");

        CheckSession(
            !registry.Add(
                1,
                static_cast<std::uintptr_t>(-1),
                created),
            "Nevalidan socket handle odbijen");

        ConnectionSession* session1 = nullptr;
        ConnectionSession* session2 = nullptr;
        ConnectionSession* session3 = nullptr;

        bool inserted =
            registry.Add(1, 101, session1) &&
            registry.Add(2, 102, session2) &&
            registry.Add(3, 103, session3);

        CheckSession(
            inserted,
            "Registrovane tri nezavisne sesije");

        CheckSession(
            inserted &&
            registry.GetTotalCount() == 3 &&
            registry.GetActiveCount() == 3,
            "Tri aktivne sesije");

        CheckSession(
            registry.FindActive(1) == session1 &&
            registry.FindActive(2) == session2 &&
            registry.FindActive(3) == session3,
            "Pronalazenje po jedinstvenom ID-u");

        CheckSession(
            !registry.Add(2, 999, created),
            "Dupli connectionId odbijen");

        CheckSession(
            registry.MarkClosed(2),
            "TCP sesija oznacena kao zatvorena");

        CheckSession(
            !registry.IsActive(2) &&
            registry.FindActive(2) == nullptr,
            "Zatvorena sesija nije aktivna");

        CheckSession(
            registry.FindAny(2) == session2 &&
            session2->GetConnectionId() == 2,
            "Objekat zatvorene sesije ostaje validan");

        CheckSession(
            registry.GetActiveCount() == 2 &&
            registry.GetTotalCount() == 3,
            "Zatvaranje menja aktivni broj");

        CheckSession(
            !registry.MarkClosed(2) &&
            !registry.MarkClosed(9999),
            "Dvostruko i nepostojece zatvaranje odbijeno");

        // ISPRAVKA:
        // Ne koristimo ime 'small', jer je
        // definisano kao makro u Windows zaglavljima.
        std::uint64_t smallBuffer[1] = { 12345 };

        std::size_t written = 999;

        CheckSession(
            !registry.SnapshotActiveIds(
                smallBuffer, 1, written) &&
            written == 0 &&
            smallBuffer[0] == 12345,
            "Premali bafer ne menja podatke");

        std::uint64_t ids[1500]{};

        CheckSession(
            registry.SnapshotActiveIds(
                ids, 1500, written) &&
            written == 2 &&
            ContainsId(ids, written, 1) &&
            ContainsId(ids, written, 3) &&
            !ContainsId(ids, written, 2),
            "Snimak sadrzi samo aktivne sesije");

        // Registracija dodatnih 1000 sesija.
        bool bulkAdded = true;

        for (std::uint64_t id = 10;
            id < 1010;
            ++id)
        {
            ConnectionSession* session = nullptr;

            if (!registry.Add(
                id,
                static_cast<std::uintptr_t>(
                    id + 100),
                session))
            {
                bulkAdded = false;
                break;
            }
        }

        CheckSession(
            bulkAdded,
            "Registrovano dodatnih 1000 sesija");

        CheckSession(
            registry.GetTotalCount() == 1003 &&
            registry.GetActiveCount() == 1002,
            "Tacni brojevi nakon 1000 registracija");

        // Cetiri stvarne radne niti istovremeno
        // dodaju i zatvaraju sesije.
        HANDLE threads[4]{};
        ProducerArgs args[4]{};

        int createdThreads = 0;

        for (int i = 0; i < 4; ++i)
        {
            args[i].registry = &registry;

            args[i].firstId =
                static_cast<std::uint64_t>(
                    2000 + i * 100);

            args[i].success = false;

            uintptr_t handle = _beginthreadex(
                nullptr,
                0,
                &AddSessionsThread,
                &args[i],
                0,
                nullptr);

            if (handle == 0)
                break;

            threads[i] =
                reinterpret_cast<HANDLE>(handle);

            ++createdThreads;
        }

        CheckSession(
            createdThreads == 4,
            "Pokrenute 4 niti za registraciju");

        for (int i = 0;
            i < createdThreads;
            ++i)
        {
            WaitForSingleObject(
                threads[i],
                INFINITE);

            CloseHandle(threads[i]);
        }

        bool concurrentSuccess =
            createdThreads == 4;

        for (int i = 0;
            i < createdThreads;
            ++i)
        {
            if (!args[i].success)
                concurrentSuccess = false;
        }

        CheckSession(
            concurrentSuccess,
            "Paralelno dodavanje 400 sesija");

        CheckSession(
            concurrentSuccess &&
            registry.GetTotalCount() == 1403 &&
            registry.GetActiveCount() == 1202,
            "Paralelno zatvaranje 200 sesija");

        CheckSession(
            concurrentSuccess &&
            registry.FindActive(2000) == nullptr &&
            registry.FindAny(2000) != nullptr &&
            registry.FindActive(2001) != nullptr,
            "Zatvorene i aktivne sesije razlikovane");

        CheckSession(
            registry.SnapshotActiveIds(
                ids, 1500, written) &&
            written == registry.GetActiveCount(),
            "Snimak svih aktivnih sesija");

        CheckSession(
            !registry.Add(2, 888, created),
            "Zatvoreni ID ne moze se ponovo koristiti");
    }
}

int RunSessionRegistryTests()
{
    sessionFailures = 0;

    std::printf(
        "\n--- SESSION REGISTRY TESTOVI ---\n");

    TestSessionLifecycle();

    std::printf(
        "Neuspesnih SessionRegistry testova: %d\n",
        sessionFailures);

    return sessionFailures;
}
