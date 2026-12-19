
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <process.h>

#include <cstdio>
#include <cstring>
#include <cstdint>

#pragma comment(lib, "Ws2_32.lib")

namespace
{
    constexpr const char* HOST = "127.0.0.1";
    constexpr unsigned short PORT = 54000;

    constexpr int GROUP_COUNT = 8;
    constexpr int MEMBERS_PER_GROUP = 4;
    constexpr int THREAD_COUNT = 8;
    constexpr int TOTAL_REQUESTS = 40000;
    constexpr int REQUESTS_PER_GROUP = TOTAL_REQUESTS / GROUP_COUNT;

    constexpr int TERMS_PER_MEMBER = 10;
    constexpr int MAX_PAYLOAD = 4096;

    // Usporavanje sluzi SAMO za test gasenja tokom opterecenja.
    constexpr DWORD REQUEST_DELAY_MS = 0;

    constexpr uint16_t VERSION = 1;
    constexpr uint16_t CONNECT = 1;
    constexpr uint16_t SEND_TERMS = 2;
    constexpr uint16_t GET_BEST_TERMS = 3;
    constexpr uint16_t ADD = 4;
    constexpr uint16_t RESPONSE = 100;
    constexpr uint16_t CONSENSUS_NOTIFY = 101;

    struct Frame
    {
        uint16_t type;
        uint32_t requestId;
        uint32_t length;
        unsigned char payload[MAX_PAYLOAD];
    };

    struct Client
    {
        SOCKET socket;
        uint32_t nextRequestId;
        unsigned long notifications;
    };

    struct GroupData
    {
        char name[65];
        Client clients[MEMBERS_PER_GROUP];
    };

    struct RequestSample
    {
        double milliseconds;
        int operation;
        int success;
    };

    struct WorkerData
    {
        int groupIndex;
        int processed;
        int successful;
        int failed;
        int stoppedEarly;
    };

    GroupData g_groups[GROUP_COUNT];
    WorkerData g_workers[THREAD_COUNT];
    RequestSample g_samples[TOTAL_REQUESTS];

    LARGE_INTEGER g_frequency;

    void Put16(unsigned char* p, uint16_t value)
    {
        p[0] = static_cast<unsigned char>(value >> 8);
        p[1] = static_cast<unsigned char>(value);
    }

    void Put32(unsigned char* p, uint32_t value)
    {
        p[0] = static_cast<unsigned char>(value >> 24);
        p[1] = static_cast<unsigned char>(value >> 16);
        p[2] = static_cast<unsigned char>(value >> 8);
        p[3] = static_cast<unsigned char>(value);
    }

    uint16_t Get16(const unsigned char* p)
    {
        return static_cast<uint16_t>(
            (static_cast<uint16_t>(p[0]) << 8) |
            static_cast<uint16_t>(p[1]));
    }

    uint32_t Get32(const unsigned char* p)
    {
        return
            (static_cast<uint32_t>(p[0]) << 24) |
            (static_cast<uint32_t>(p[1]) << 16) |
            (static_cast<uint32_t>(p[2]) << 8) |
            static_cast<uint32_t>(p[3]);
    }

    bool SendAll(SOCKET socket, const unsigned char* data, int count)
    {
        int sent = 0;

        while (sent < count)
        {
            int result = send(
                socket,
                reinterpret_cast<const char*>(data + sent),
                count - sent,
                0);

            if (result <= 0)
                return false;

            sent += result;
        }

        return true;
    }

    bool ReceiveAll(SOCKET socket, unsigned char* data, int count)
    {
        int received = 0;

        while (received < count)
        {
            int result = recv(
                socket,
                reinterpret_cast<char*>(data + received),
                count - received,
                0);

            if (result <= 0)
                return false;

            received += result;
        }

        return true;
    }

    bool SendFrame(
        Client& client,
        uint16_t type,
        uint32_t requestId,
        const unsigned char* payload,
        uint32_t payloadLength)
    {
        if (payloadLength > MAX_PAYLOAD)
            return false;

        unsigned char header[12];

        Put16(header, type);
        Put16(header + 2, VERSION);
        Put32(header + 4, payloadLength);
        Put32(header + 8, requestId);

        if (!SendAll(client.socket, header, 12))
            return false;

        if (payloadLength > 0)
        {
            if (!payload)
                return false;

            if (!SendAll(
                client.socket,
                payload,
                static_cast<int>(payloadLength)))
                return false;
        }

        return true;
    }

    bool ReceiveFrame(Client& client, Frame& frame)
    {
        unsigned char header[12];

        if (!ReceiveAll(client.socket, header, 12))
            return false;

        frame.type = Get16(header);
        const uint16_t version = Get16(header + 2);
        frame.length = Get32(header + 4);
        frame.requestId = Get32(header + 8);

        if (version != VERSION || frame.length > MAX_PAYLOAD)
            return false;

        if (frame.length > 0)
        {
            if (!ReceiveAll(
                client.socket,
                frame.payload,
                static_cast<int>(frame.length)))
                return false;
        }

        return true;
    }

    bool ConnectSocket(Client& client)
    {
        client.socket = INVALID_SOCKET;
        client.nextRequestId = 0;
        client.notifications = 0;

        SOCKET socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

        if (socket == INVALID_SOCKET)
            return false;

        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_port = htons(PORT);

        if (inet_pton(AF_INET, HOST, &address.sin_addr) != 1)
        {
            closesocket(socket);
            return false;
        }

        if (connect(
            socket,
            reinterpret_cast<sockaddr*>(&address),
            sizeof(address)) == SOCKET_ERROR)
        {
            closesocket(socket);
            return false;
        }

        DWORD timeout = 5000;

        setsockopt(
            socket,
            SOL_SOCKET,
            SO_RCVTIMEO,
            reinterpret_cast<const char*>(&timeout),
            sizeof(timeout));

        setsockopt(
            socket,
            SOL_SOCKET,
            SO_SNDTIMEO,
            reinterpret_cast<const char*>(&timeout),
            sizeof(timeout));

        client.socket = socket;
        return true;
    }

    void CloseClients()
    {
        for (int group = 0; group < GROUP_COUNT; ++group)
        {
            for (int member = 0; member < MEMBERS_PER_GROUP; ++member)
            {
                SOCKET& socket = g_groups[group].clients[member].socket;

                if (socket != INVALID_SOCKET)
                {
                    shutdown(socket, SD_BOTH);
                    closesocket(socket);
                    socket = INVALID_SOCKET;
                }
            }
        }
    }

    bool AppendName(
        unsigned char* buffer,
        int& position,
        int capacity,
        const char* name)
    {
        if (!name)
            return false;

        const size_t length = strlen(name);

        if (length == 0 || length > 64)
            return false;

        if (position + 2 + static_cast<int>(length) > capacity)
            return false;

        Put16(buffer + position, static_cast<uint16_t>(length));
        position += 2;

        memcpy(buffer + position, name, length);
        position += static_cast<int>(length);

        return true;
    }

    int MakeTerms(int group, int member, unsigned char* payload)
    {
        const int firstTerm = group * 50 + member * TERMS_PER_MEMBER;

        Put16(payload, TERMS_PER_MEMBER);

        for (int i = 0; i < TERMS_PER_MEMBER; ++i)
        {
            Put32(
                payload + 2 + i * 4,
                static_cast<uint32_t>(firstTerm + i));
        }

        return 2 + TERMS_PER_MEMBER * 4;
    }

    bool ValidateBestTerms(const Frame& frame, int groupIndex)
    {
        if (frame.length < 10)
            return false;

        const uint32_t maxVotes = Get32(frame.payload + 4);
        const uint16_t count = Get16(frame.payload + 8);

        const int expectedCount = MEMBERS_PER_GROUP * TERMS_PER_MEMBER;

        if (maxVotes != 1 || count != expectedCount)
            return false;

        if (frame.length != static_cast<uint32_t>(10 + count * 4))
            return false;

        for (int i = 0; i < expectedCount; ++i)
        {
            const uint32_t actual = Get32(frame.payload + 10 + i * 4);
            const uint32_t expected =
                static_cast<uint32_t>(groupIndex * 50 + i);

            if (actual != expected)
                return false;
        }

        return true;
    }

    bool ExecuteRequest(
        Client& client,
        uint16_t operation,
        const unsigned char* payload,
        uint32_t payloadLength,
        int groupIndex,
        double& elapsedMs)
    {
        LARGE_INTEGER start = {};
        LARGE_INTEGER finish = {};

        const uint32_t requestId = ++client.nextRequestId;

        QueryPerformanceCounter(&start);

        if (!SendFrame(
            client,
            operation,
            requestId,
            payload,
            payloadLength))
            return false;

        Frame frame = {};

        for (;;)
        {
            if (!ReceiveFrame(client, frame))
                return false;

            if (frame.type == CONSENSUS_NOTIFY)
            {
                ++client.notifications;
                continue;
            }

            if (frame.type != RESPONSE)
                return false;

            if (frame.requestId != requestId)
                return false;

            QueryPerformanceCounter(&finish);

            elapsedMs =
                1000.0 *
                static_cast<double>(finish.QuadPart - start.QuadPart) /
                static_cast<double>(g_frequency.QuadPart);

            if (frame.length < 4)
                return false;

            if (Get16(frame.payload) != operation)
                return false;

            if (Get16(frame.payload + 2) != 0)
                return false;

            if (operation == GET_BEST_TERMS)
                return ValidateBestTerms(frame, groupIndex);

            return true;
        }
    }

    bool PrepareGroup(int groupIndex)
    {
        GroupData& group = g_groups[groupIndex];

        const unsigned long pid = GetCurrentProcessId();
        const unsigned long long tick =
            static_cast<unsigned long long>(GetTickCount64());

        sprintf_s(
            group.name,
            sizeof(group.name),
            "ST2_%lu_%llu_%d",
            pid,
            tick,
            groupIndex);

        // Prvi CONNECT kreira grupu.
        if (!ConnectSocket(group.clients[0]))
            return false;

        char names[MEMBERS_PER_GROUP][65] = {};

        for (int member = 0; member < MEMBERS_PER_GROUP; ++member)
        {
            sprintf_s(
                names[member],
                sizeof(names[member]),
                "ST2M_%d_%d",
                groupIndex,
                member);
        }

        unsigned char payload[MAX_PAYLOAD] = {};
        int position = 0;
        double elapsed = 0.0;

        if (!AppendName(payload, position, MAX_PAYLOAD, group.name))
            return false;

        if (!AppendName(payload, position, MAX_PAYLOAD, names[0]))
            return false;

        if (!ExecuteRequest(
            group.clients[0],
            CONNECT,
            payload,
            static_cast<uint32_t>(position),
            groupIndex,
            elapsed))
            return false;

        // Prvi clan dodaje preostala tri clana.
        for (int member = 1; member < MEMBERS_PER_GROUP; ++member)
        {
            position = 0;

            if (!AppendName(
                payload,
                position,
                MAX_PAYLOAD,
                names[member]))
                return false;

            if (!ExecuteRequest(
                group.clients[0],
                ADD,
                payload,
                static_cast<uint32_t>(position),
                groupIndex,
                elapsed))
                return false;
        }

        // Preostala tri clana se povezuju.
        for (int member = 1; member < MEMBERS_PER_GROUP; ++member)
        {
            if (!ConnectSocket(group.clients[member]))
                return false;

            position = 0;

            if (!AppendName(payload, position, MAX_PAYLOAD, group.name))
                return false;

            if (!AppendName(
                payload,
                position,
                MAX_PAYLOAD,
                names[member]))
                return false;

            if (!ExecuteRequest(
                group.clients[member],
                CONNECT,
                payload,
                static_cast<uint32_t>(position),
                groupIndex,
                elapsed))
                return false;
        }

        // Svaki clan ima deset svojih termina.
        // Skupovi se ne preklapaju, pa nema konsenzusa.
        for (int member = 0; member < MEMBERS_PER_GROUP; ++member)
        {
            const int length = MakeTerms(groupIndex, member, payload);

            if (!ExecuteRequest(
                group.clients[member],
                SEND_TERMS,
                payload,
                static_cast<uint32_t>(length),
                groupIndex,
                elapsed))
                return false;
        }

        return true;
    }

    unsigned __stdcall WorkerEntry(void* parameter)
    {
        WorkerData* worker = static_cast<WorkerData*>(parameter);

        if (!worker)
            return 0;

        const int groupIndex = worker->groupIndex;
        GroupData& group = g_groups[groupIndex];

        worker->processed = 0;
        worker->successful = 0;
        worker->failed = 0;
        worker->stoppedEarly = 0;

        unsigned char payload[MAX_PAYLOAD] = {};

        for (int i = 0; i < REQUESTS_PER_GROUP; ++i)
        {
            // KLJUCNA IZMJENA:
            // Usporava slanje zahtjeva kako bismo stigli
            // ugasiti server dok traje opterecenje.
            Sleep(REQUEST_DELAY_MS);

            const int memberIndex = i % MEMBERS_PER_GROUP;
            Client& client = group.clients[memberIndex];

            const bool getBest = (i % 5 == 0);

            const uint16_t operation =
                getBest ? GET_BEST_TERMS : SEND_TERMS;

            uint32_t payloadLength = 0;

            if (!getBest)
            {
                payloadLength = static_cast<uint32_t>(
                    MakeTerms(groupIndex, memberIndex, payload));
            }

            double elapsedMs = 0.0;

            const bool ok = ExecuteRequest(
                client,
                operation,
                getBest ? nullptr : payload,
                payloadLength,
                groupIndex,
                elapsedMs);

            const int sampleIndex =
                groupIndex * REQUESTS_PER_GROUP + i;

            g_samples[sampleIndex].milliseconds = elapsedMs;
            g_samples[sampleIndex].operation = operation;
            g_samples[sampleIndex].success = ok ? 1 : 0;

            ++worker->processed;

            if (ok)
            {
                ++worker->successful;
            }
            else
            {
                ++worker->failed;
                worker->stoppedEarly = 1;

                // Poslije gasenja servera nema smisla
                // slati nove zahtjeve na prekinutu konekciju.
                break;
            }
        }

        return 0;
    }

    void CloseThreadHandles(HANDLE* handles, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            if (handles[i] != nullptr)
            {
                WaitForSingleObject(handles[i], INFINITE);
                CloseHandle(handles[i]);
                handles[i] = nullptr;
            }
        }
    }

    void WriteCsv()
    {
        FILE* file = nullptr;

        const char* path =
            "C:\\Users\\Korisnik\\Desktop\\IKP\\"
            "StressTests2\\StressTest2_latencies.csv";

        if (fopen_s(&file, path, "w") != 0)
        {
            path = "StressTest2_latencies.csv";

            if (fopen_s(&file, path, "w") != 0)
            {
                printf("[CSV] Nije moguce otvoriti fajl.\n");
                return;
            }
        }

        fprintf(
            file,
            "group,request,operation,success,rtt_ms\n");

        for (int group = 0; group < GROUP_COUNT; ++group)
        {
            const WorkerData& worker = g_workers[group];

            for (int i = 0; i < worker.processed; ++i)
            {
                const int index =
                    group * REQUESTS_PER_GROUP + i;

                const RequestSample& sample = g_samples[index];

                fprintf(
                    file,
                    "%d,%d,%d,%d,%.6f\n",
                    group,
                    i + 1,
                    sample.operation,
                    sample.success,
                    sample.milliseconds);
            }
        }

        fclose(file);

        printf("[CSV] %s\n", path);
    }
}

int main()
{
    printf("=== IKP STRESS TEST 2 ===\n");
    printf(
        "%d grupa | %d clanova po grupi | "
        "%d zahteva | %d niti\n",
        GROUP_COUNT,
        MEMBERS_PER_GROUP,
        TOTAL_REQUESTS,
        THREAD_COUNT);

    printf(
        "[MODE] Kontrolisano gasenje: Sleep(%lu) ms po zahtevu\n\n",
        static_cast<unsigned long>(REQUEST_DELAY_MS));

    if (TOTAL_REQUESTS % GROUP_COUNT != 0)
    {
        printf("[ERROR] Broj zahteva mora biti deljiv brojem grupa.\n");
        return 1;
    }

    if (GROUP_COUNT != THREAD_COUNT)
    {
        printf("[ERROR] Potrebna je jedna nit po grupi.\n");
        return 1;
    }

    for (int group = 0; group < GROUP_COUNT; ++group)
    {
        for (int member = 0; member < MEMBERS_PER_GROUP; ++member)
            g_groups[group].clients[member].socket = INVALID_SOCKET;
    }

    WSADATA wsa = {};

    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    {
        printf("[ERROR] WSAStartup nije uspio.\n");
        return 1;
    }

    if (!QueryPerformanceFrequency(&g_frequency) ||
        g_frequency.QuadPart <= 0)
    {
        printf("[ERROR] QueryPerformanceFrequency nije uspio.\n");
        WSACleanup();
        return 1;
    }

    bool setupOk = true;

    for (int group = 0; group < GROUP_COUNT; ++group)
    {
        if (!PrepareGroup(group))
        {
            printf(
                "[SETUP] Greska pri pripremi grupe %d.\n",
                group + 1);

            setupOk = false;
            break;
        }

        printf(
            "[SETUP] Grupa %d/%d spremna (%d clana)\n",
            group + 1,
            GROUP_COUNT,
            MEMBERS_PER_GROUP);
    }

    if (!setupOk)
    {
        CloseClients();
        WSACleanup();
        return 1;
    }

    HANDLE handles[THREAD_COUNT] = {};

    printf("\n[RUN] Pocetak %d konkurentnih zahteva...\n",
        TOTAL_REQUESTS);

    fflush(stdout);

    LARGE_INTEGER start = {};
    LARGE_INTEGER finish = {};

    QueryPerformanceCounter(&start);

    int createdThreads = 0;

    for (int i = 0; i < THREAD_COUNT; ++i)
    {
        g_workers[i].groupIndex = i;

        uintptr_t handle = _beginthreadex(
            nullptr,
            0,
            WorkerEntry,
            &g_workers[i],
            0,
            nullptr);

        if (handle == 0)
        {
            printf("[ERROR] Kreiranje niti %d nije uspjelo.\n", i);
            break;
        }

        handles[i] = reinterpret_cast<HANDLE>(handle);
        ++createdThreads;
    }

    CloseThreadHandles(handles, createdThreads);

    QueryPerformanceCounter(&finish);

    const double seconds =
        static_cast<double>(finish.QuadPart - start.QuadPart) /
        static_cast<double>(g_frequency.QuadPart);

    int processed = 0;
    int successful = 0;
    int failed = 0;

    double totalRtt = 0.0;
    double maxRtt = 0.0;

    for (int group = 0; group < createdThreads; ++group)
    {
        const WorkerData& worker = g_workers[group];

        processed += worker.processed;
        successful += worker.successful;
        failed += worker.failed;

        for (int i = 0; i < worker.processed; ++i)
        {
            const RequestSample& sample =
                g_samples[group * REQUESTS_PER_GROUP + i];

            if (sample.success)
            {
                totalRtt += sample.milliseconds;

                if (sample.milliseconds > maxRtt)
                    maxRtt = sample.milliseconds;
            }
        }
    }

    const int unexecuted = TOTAL_REQUESTS - processed;

    // Zavrsna provjera svih grupa radi se samo ako
    // test nije prekinut gasenjem servera.
    int verifiedGroups = 0;

    if (successful == TOTAL_REQUESTS &&
        failed == 0 &&
        createdThreads == THREAD_COUNT)
    {
        for (int group = 0; group < GROUP_COUNT; ++group)
        {
            double elapsed = 0.0;

            if (ExecuteRequest(
                g_groups[group].clients[0],
                GET_BEST_TERMS,
                nullptr,
                0,
                group,
                elapsed))
            {
                ++verifiedGroups;
            }
        }
    }

    unsigned long notifications = 0;

    for (int group = 0; group < GROUP_COUNT; ++group)
    {
        for (int member = 0; member < MEMBERS_PER_GROUP; ++member)
        {
            notifications +=
                g_groups[group].clients[member].notifications;
        }
    }

    const double averageRtt =
        successful > 0 ? totalRtt / successful : 0.0;

    const double requestsPerSecond =
        seconds > 0.0 ? processed / seconds : 0.0;

    printf("\n=== REZULTATI STRESS TESTA 2 ===\n");
    printf("Planirano:         %d\n", TOTAL_REQUESTS);
    printf("Obradjeno:         %d\n", processed);
    printf("Uspesno:           %d\n", successful);
    printf("Neuspesno:         %d\n", failed);
    printf("Neizvrseno:        %d\n", unexecuted);
    printf("Trajanje:          %.3f s\n", seconds);
    printf("Prosecni RTT:      %.3f ms\n", averageRtt);
    printf("Najveci RTT:       %.3f ms\n", maxRtt);
    printf("Zahteva/sekundi:   %.1f\n", requestsPerSecond);
    printf("NOTIFY poruke:     %lu\n", notifications);
    printf(
        "Proverene grupe:   %d/%d\n",
        verifiedGroups,
        GROUP_COUNT);

    const bool success =
        createdThreads == THREAD_COUNT &&
        processed == TOTAL_REQUESTS &&
        successful == TOTAL_REQUESTS &&
        failed == 0 &&
        unexecuted == 0 &&
        notifications == 0 &&
        verifiedGroups == GROUP_COUNT;

    if (success)
    {
        printf("Rezultat:          PASS\n");
    }
    else
    {
        printf("Rezultat:          INCOMPLETE / FAIL\n");

        if (failed > 0 || unexecuted > 0)
        {
            printf(
                "[INFO] Ako je server namjerno ugasen tokom testa,\n"
                "       prekinuti zahtjevi su ocekivani.\n");
        }
    }

    WriteCsv();

    CloseClients();
    WSACleanup();

    return success ? 0 : 1;
}
