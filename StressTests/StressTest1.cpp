
#define WIN32_LEAN_AND_MEAN

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#pragma comment(lib, "Ws2_32.lib")

namespace
{
    constexpr int MEMBERS = 100;
    constexpr int TERMS = 1000;
    constexpr int UPDATES = 10000;
    constexpr int WORKERS = 8;

    constexpr int ACTIVE_MEMBERS = MEMBERS - 2;
    constexpr int MAX_FRAME = 4096;
    constexpr int HEADER_SIZE = 12;

    struct Session
    {
        SOCKET socket = INVALID_SOCKET;
        std::uint32_t nextId = 1;
        unsigned long notifications = 0;
        bool usable = false;
        int error = 0;
    };

    struct WorkerContext
    {
        int workerId = 0;
        HANDLE startEvent = nullptr;

        int passed = 0;
        int failed = 0;

        double sumMs = 0.0;
        double maxMs = 0.0;
    };

    Session sessions[MEMBERS];
    WorkerContext workers[WORKERS];
    double responseTimes[UPDATES];

    LARGE_INTEGER frequency{};

    // =====================================
    // BINARNI PROTOKOL
    // =====================================

    void Put16(
        unsigned char* p,
        std::uint16_t x)
    {
        p[0] = static_cast<unsigned char>(x >> 8);
        p[1] = static_cast<unsigned char>(x);
    }

    void Put32(
        unsigned char* p,
        std::uint32_t x)
    {
        p[0] = static_cast<unsigned char>(x >> 24);
        p[1] = static_cast<unsigned char>(x >> 16);
        p[2] = static_cast<unsigned char>(x >> 8);
        p[3] = static_cast<unsigned char>(x);
    }

    std::uint16_t Get16(
        const unsigned char* p)
    {
        return static_cast<std::uint16_t>(
            (static_cast<std::uint16_t>(p[0]) << 8)
            | p[1]);
    }

    std::uint32_t Get32(
        const unsigned char* p)
    {
        return
            (static_cast<std::uint32_t>(p[0]) << 24) |
            (static_cast<std::uint32_t>(p[1]) << 16) |
            (static_cast<std::uint32_t>(p[2]) << 8) |
            static_cast<std::uint32_t>(p[3]);
    }

    // =====================================
    // TCP SLANJE I PRIJEM
    // =====================================

    bool SendAll(
        SOCKET s,
        const unsigned char* data,
        int size)
    {
        int offset = 0;

        while (offset < size)
        {
            const int sent = send(
                s,
                reinterpret_cast<const char*>(
                    data + offset),
                size - offset,
                0);

            if (sent <= 0)
                return false;

            offset += sent;
        }

        return true;
    }

    bool ReceiveAll(
        SOCKET s,
        unsigned char* data,
        int size)
    {
        int offset = 0;

        while (offset < size)
        {
            const int received = recv(
                s,
                reinterpret_cast<char*>(
                    data + offset),
                size - offset,
                0);

            if (received <= 0)
                return false;

            offset += received;
        }

        return true;
    }

    bool OpenSession(Session& session)
    {
        session.socket = socket(
            AF_INET,
            SOCK_STREAM,
            IPPROTO_TCP);

        if (session.socket == INVALID_SOCKET)
            return false;

        const int timeoutMs = 30000;

        setsockopt(
            session.socket,
            SOL_SOCKET,
            SO_RCVTIMEO,
            reinterpret_cast<const char*>(
                &timeoutMs),
            sizeof(timeoutMs));

        setsockopt(
            session.socket,
            SOL_SOCKET,
            SO_SNDTIMEO,
            reinterpret_cast<const char*>(
                &timeoutMs),
            sizeof(timeoutMs));

        sockaddr_in address{};

        address.sin_family = AF_INET;
        address.sin_port = htons(54000);

        if (InetPtonA(
            AF_INET,
            "127.0.0.1",
            &address.sin_addr) != 1)
        {
            return false;
        }

        if (connect(
            session.socket,
            reinterpret_cast<const sockaddr*>(
                &address),
            sizeof(address)) == SOCKET_ERROR)
        {
            session.error = WSAGetLastError();
            return false;
        }

        session.usable = true;
        return true;
    }

    // Salje jedan zahtev i ceka odgovarajuci
    // RESPONSE. Usput cita eventualne NOTIFY
    // poruke koje stignu preko istog soketa.

    bool Exchange(
        Session& session,
        std::uint16_t operation,
        const unsigned char* payload,
        int payloadLength)
    {
        if (!session.usable ||
            payloadLength < 0 ||
            payloadLength > MAX_FRAME - HEADER_SIZE)
        {
            return false;
        }

        unsigned char outbound[MAX_FRAME]{};

        const std::uint32_t requestId =
            session.nextId++;

        Put16(outbound, operation);
        Put16(outbound + 2, 1);

        Put32(
            outbound + 4,
            static_cast<std::uint32_t>(
                payloadLength));

        Put32(outbound + 8, requestId);

        if (payloadLength > 0)
        {
            std::memcpy(
                outbound + HEADER_SIZE,
                payload,
                payloadLength);
        }

        if (!SendAll(
            session.socket,
            outbound,
            HEADER_SIZE + payloadLength))
        {
            session.error = WSAGetLastError();
            session.usable = false;
            return false;
        }

        for (;;)
        {
            unsigned char header[HEADER_SIZE]{};

            unsigned char receivedPayload[
                MAX_FRAME - HEADER_SIZE]{};

                if (!ReceiveAll(
                    session.socket,
                    header,
                    HEADER_SIZE))
                {
                    session.error = WSAGetLastError();
                    session.usable = false;
                    return false;
                }

                const std::uint16_t type =
                    Get16(header);

                const std::uint16_t version =
                    Get16(header + 2);

                const std::uint32_t length =
                    Get32(header + 4);

                const std::uint32_t incomingId =
                    Get32(header + 8);

                if (version != 1 ||
                    length > MAX_FRAME - HEADER_SIZE)
                {
                    session.error = -1;
                    session.usable = false;
                    return false;
                }

                if (length > 0 &&
                    !ReceiveAll(
                        session.socket,
                        receivedPayload,
                        static_cast<int>(length)))
                {
                    session.error = WSAGetLastError();
                    session.usable = false;
                    return false;
                }

                if (type == 101 && incomingId == 0)
                {
                    ++session.notifications;
                    continue;
                }

                if (type != 100 ||
                    incomingId != requestId ||
                    length < 4 ||
                    Get16(receivedPayload) != operation ||
                    Get16(receivedPayload + 2) != 0)
                {
                    session.error =
                        (type == 100 && length >= 4)
                        ? Get16(receivedPayload + 2)
                        : -2;

                    session.usable = false;
                    return false;
                }

                return true;
        }
    }

    // =====================================
    // OPERACIJE SERVERA
    // =====================================

    int MakeNamePayload(
        const char* name,
        unsigned char* payload)
    {
        const int len =
            static_cast<int>(std::strlen(name));

        Put16(
            payload,
            static_cast<std::uint16_t>(len));

        std::memcpy(
            payload + 2,
            name,
            len);

        return len + 2;
    }

    bool ConnectMember(
        Session& session,
        const char* group,
        const char* name)
    {
        unsigned char payload[140]{};

        int len =
            MakeNamePayload(group, payload);

        len += MakeNamePayload(
            name,
            payload + len);

        return Exchange(
            session,
            1,
            payload,
            len);
    }

    bool AddMember(
        Session& owner,
        const char* name)
    {
        unsigned char payload[70]{};

        const int len =
            MakeNamePayload(name, payload);

        return Exchange(
            owner,
            4,
            payload,
            len);
    }

    bool SendTerms(
        Session& session,
        const int* terms,
        int count)
    {
        if (count < 0 || count > TERMS)
            return false;

        unsigned char payload[
            2 + 4 * TERMS]{};

            Put16(
                payload,
                static_cast<std::uint16_t>(count));

            for (int i = 0; i < count; ++i)
            {
                Put32(
                    payload + 2 + 4 * i,
                    static_cast<std::uint32_t>(
                        terms[i]));
            }

            return Exchange(
                session,
                2,
                payload,
                2 + 4 * count);
    }

    // =====================================
    // ZATVARANJE KONEKCIJA
    // =====================================

    void CloseAllSessions()
    {
        for (int i = 0; i < MEMBERS; ++i)
        {
            if (sessions[i].socket != INVALID_SOCKET)
            {
                shutdown(
                    sessions[i].socket,
                    SD_BOTH);

                closesocket(
                    sessions[i].socket);

                sessions[i].socket = INVALID_SOCKET;
            }

            sessions[i].usable = false;
        }
    }

    // =====================================
    // PRIPREMA GRUPE SA 100 CLANOVA
    // =====================================

    bool PrepareGroup()
    {
        char group[64]{};

        sprintf_s(
            group,
            "Stress_%lu_%lu",
            static_cast<unsigned long>(
                GetCurrentProcessId()),
            static_cast<unsigned long>(
                GetTickCount()));

        int full[TERMS]{};
        int even[TERMS / 2]{};
        int odd[TERMS / 2]{};

        for (int i = 0; i < TERMS; ++i)
        {
            full[i] = i;

            if (i % 2 == 0)
                even[i / 2] = i;
            else
                odd[i / 2] = i;
        }

        std::printf(
            "[SETUP] Grupa: %s\n",
            group);

        for (int i = 0; i < MEMBERS; ++i)
        {
            char name[16]{};

            sprintf_s(
                name,
                "S%02d",
                i);

            if (i != 0 &&
                !AddMember(
                    sessions[0],
                    name))
            {
                std::printf(
                    "[GRESKA] ADD %s, code=%d\n",
                    name,
                    sessions[0].error);

                return false;
            }

            if (!OpenSession(sessions[i]))
            {
                std::printf(
                    "[GRESKA] TCP konekcija %d, code=%d\n",
                    i,
                    sessions[i].error);

                return false;
            }

            if (!ConnectMember(
                sessions[i],
                group,
                name))
            {
                std::printf(
                    "[GRESKA] CONNECT %s, code=%d\n",
                    name,
                    sessions[i].error);

                return false;
            }

            if ((i + 1) % 20 == 0)
            {
                std::printf(
                    "[SETUP] Povezano %d/%d clanova\n",
                    i + 1,
                    MEMBERS);
            }
        }

        // Prva dva clana imaju nepoklapajuce
        // izbore. Ostalih 98 bira sve termine.
        // Konsenzus je zato prazan.

        for (int i = 0; i < MEMBERS; ++i)
        {
            const int* selected =
                (i == 0) ? even :
                (i == 1) ? odd :
                full;

            const int count =
                (i < 2)
                ? TERMS / 2
                : TERMS;

            if (!SendTerms(
                sessions[i],
                selected,
                count))
            {
                std::printf(
                    "[GRESKA] Pocetni SEND_TERMS %d, "
                    "code=%d\n",
                    i,
                    sessions[i].error);

                return false;
            }
        }

        std::printf(
            "[SETUP] Svih 100 clanova "
            "ima pocetni izbor.\n");

        return true;
    }

    // =====================================
    // RADNE NITI - 10000 IZMENA
    // =====================================

    DWORD WINAPI WorkerMain(LPVOID argument)
    {
        WorkerContext* worker =
            static_cast<WorkerContext*>(argument);

        if (WaitForSingleObject(
            worker->startEvent,
            INFINITE) != WAIT_OBJECT_0)
        {
            return 1;
        }

        int full[TERMS]{};

        for (int i = 0; i < TERMS; ++i)
            full[i] = i;

        const int rounds =
            (UPDATES + ACTIVE_MEMBERS - 1)
            / ACTIVE_MEMBERS;

        for (int round = 0; round < rounds; ++round)
        {
            for (int i = 2 + worker->workerId;
                i < MEMBERS;
                i += WORKERS)
            {
                const int serial =
                    round * ACTIVE_MEMBERS + (i - 2);

                if (serial >= UPDATES)
                    continue;

                // Naizmenicno saljemo
                // 999 i 1000 termina.
                // Svaki zahtev menja izbor termina 999.

                const int count =
                    (round % 2 == 0)
                    ? 999
                    : 1000;

                LARGE_INTEGER begin{};
                LARGE_INTEGER end{};

                QueryPerformanceCounter(&begin);

                const bool ok = SendTerms(
                    sessions[i],
                    full,
                    count);

                QueryPerformanceCounter(&end);

                const double milliseconds =
                    1000.0 *
                    static_cast<double>(
                        end.QuadPart - begin.QuadPart) /
                    static_cast<double>(
                        frequency.QuadPart);

                responseTimes[serial] =
                    ok ? milliseconds : -1.0;

                if (ok)
                {
                    ++worker->passed;

                    worker->sumMs += milliseconds;

                    if (milliseconds > worker->maxMs)
                    {
                        worker->maxMs = milliseconds;
                    }
                }
                else
                {
                    ++worker->failed;

                    if (worker->failed <= 2)
                    {
                        std::printf(
                            "[GRESKA] worker=%d "
                            "clan=%d req=%d code=%d\n",
                            worker->workerId,
                            i,
                            serial,
                            sessions[i].error);
                    }
                }
            }
        }

        return 0;
    }

    // =====================================
    // CUVA REZULTATE U CSV
    // =====================================

    void SaveCsv()
    {
        FILE* csv = nullptr;

        if (fopen_s(
            &csv,
            "StressTest1_latencies.csv",
            "w") != 0 || !csv)
        {
            std::printf(
                "[WARN] Ne mogu da napravim CSV fajl.\n");

            return;
        }

        std::fprintf(
            csv,
            "request_number,member,round,"
            "success,rtt_ms\n");

        for (int i = 0; i < UPDATES; ++i)
        {
            std::fprintf(
                csv,
                "%d,%d,%d,%d,%.6f\n",
                i + 1,
                i % ACTIVE_MEMBERS + 2,
                i / ACTIVE_MEMBERS,
                responseTimes[i] >= 0 ? 1 : 0,
                responseTimes[i]);
        }

        std::fclose(csv);

        char cwd[MAX_PATH]{};

        GetCurrentDirectoryA(
            MAX_PATH,
            cwd);

        std::printf(
            "[CSV] %s\\StressTest1_latencies.csv\n",
            cwd);
    }
}

// =====================================
// MAIN
// =====================================

int main()
{
    std::printf(
        "=== IKP STRESS TEST 1 ===\n");

    std::printf(
        "100 clanova | 1000 termina | "
        "%d izmena | 8 niti\n\n",
        UPDATES);

    WSADATA wsa{};

    if (WSAStartup(
        MAKEWORD(2, 2),
        &wsa) != 0)
    {
        std::printf(
            "[GRESKA] WSAStartup.\n");

        return 1;
    }

    QueryPerformanceFrequency(
        &frequency);

    for (int i = 0; i < UPDATES; ++i)
        responseTimes[i] = -1.0;

    // Priprema grupe se ne racuna
    // u trajanje 10000 izmena.

    if (!PrepareGroup())
    {
        CloseAllSessions();
        WSACleanup();
        return 1;
    }

    HANDLE startEvent = CreateEventA(
        nullptr,
        TRUE,
        FALSE,
        nullptr);

    HANDLE threadHandles[WORKERS]{};

    int started = 0;

    if (startEvent)
    {
        for (int i = 0; i < WORKERS; ++i)
        {
            workers[i].workerId = i;
            workers[i].startEvent = startEvent;

            threadHandles[i] = CreateThread(
                nullptr,
                0,
                WorkerMain,
                &workers[i],
                0,
                nullptr);

            if (!threadHandles[i])
                break;

            ++started;
        }
    }

    if (started != WORKERS)
    {
        std::printf(
            "[GRESKA] Nije moguce pokrenuti "
            "sve niti.\n");

        if (startEvent)
            SetEvent(startEvent);

        if (started)
        {
            WaitForMultipleObjects(
                started,
                threadHandles,
                TRUE,
                INFINITE);
        }

        for (int i = 0; i < started; ++i)
            CloseHandle(threadHandles[i]);

        if (startEvent)
            CloseHandle(startEvent);

        CloseAllSessions();
        WSACleanup();

        return 1;
    }

    std::printf(
        "[RUN] Pocetak %d izmena izbora...\n",
        UPDATES);

    LARGE_INTEGER start{};
    LARGE_INTEGER stop{};

    QueryPerformanceCounter(&start);

    SetEvent(startEvent);

    WaitForMultipleObjects(
        WORKERS,
        threadHandles,
        TRUE,
        INFINITE);

    QueryPerformanceCounter(&stop);

    for (int i = 0; i < WORKERS; ++i)
        CloseHandle(threadHandles[i]);

    CloseHandle(startEvent);

    // =====================================
    // OBRADA REZULTATA
    // =====================================

    int passed = 0;
    int failed = 0;

    double sumMs = 0.0;
    double maxMs = 0.0;

    unsigned long notifications = 0;

    for (int i = 0; i < WORKERS; ++i)
    {
        passed += workers[i].passed;
        failed += workers[i].failed;

        sumMs += workers[i].sumMs;

        if (workers[i].maxMs > maxMs)
            maxMs = workers[i].maxMs;
    }

    for (int i = 0; i < MEMBERS; ++i)
        notifications += sessions[i].notifications;

    const double seconds =
        static_cast<double>(
            stop.QuadPart - start.QuadPart) /
        static_cast<double>(
            frequency.QuadPart);

    std::printf(
        "\n========== REZULTATI ==========\n");

    std::printf(
        "Zahteva ukupno:   %d\n",
        UPDATES);

    std::printf(
        "Uspesno:          %d\n",
        passed);

    std::printf(
        "Neuspesno:        %d\n",
        failed);

    std::printf(
        "Trajanje:         %.3f s\n",
        seconds);

    std::printf(
        "Prosecni RTT:     %.3f ms\n",
        passed ? sumMs / passed : 0.0);

    std::printf(
        "Najveci RTT:      %.3f ms\n",
        maxMs);

    std::printf(
        "Zahteva/sekundi:  %.1f\n",
        seconds > 0 ? passed / seconds : 0.0);

    std::printf(
        "Procitane NOTIFY: %lu\n",
        notifications);

    std::printf(
        "Rezultat:         %s\n",
        (passed == UPDATES && failed == 0)
        ? "PASS"
        : "FAIL");

    std::printf(
        "==============================\n");

    SaveCsv();

    CloseAllSessions();

    WSACleanup();

    return (passed == UPDATES && failed == 0)
        ? 0
        : 1;
}
