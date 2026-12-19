
#include <winsock2.h>
#include <ws2tcpip.h>

#include "ConnectionTable.h"
#include "Sender.h"
#include "Protocol.h"

#include <cstdio>
#include <cstdint>
#include <cstring>

#pragma comment(lib, "Ws2_32.lib")

namespace
{
    int failed = 0;

    void Check(bool condition, const char* name)
    {
        std::printf("[%s] %s\n",
            condition ? "PASS" : "FAIL",
            name);

        if (!condition)
            ++failed;
    }

    // Pravi pravi TCP par na lokalnom racunaru.
    // client = klijentski soket
    // server = soket prihvacen preko accept()
    bool OpenTcpPair(
        SOCKET& client,
        SOCKET& server)
    {
        client = INVALID_SOCKET;
        server = INVALID_SOCKET;

        SOCKET listener = socket(
            AF_INET, SOCK_STREAM, IPPROTO_TCP);

        if (listener == INVALID_SOCKET)
            return false;

        bool success = false;

        do
        {
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr =
                htonl(INADDR_LOOPBACK);
            address.sin_port = htons(0);

            if (bind(
                listener,
                reinterpret_cast<sockaddr*>(&address),
                sizeof(address)) == SOCKET_ERROR)
            {
                break;
            }

            if (listen(listener, 2) == SOCKET_ERROR)
                break;

            int addressLength = sizeof(address);

            if (getsockname(
                listener,
                reinterpret_cast<sockaddr*>(&address),
                &addressLength) == SOCKET_ERROR)
            {
                break;
            }

            client = socket(
                AF_INET, SOCK_STREAM, IPPROTO_TCP);

            if (client == INVALID_SOCKET)
                break;

            if (connect(
                client,
                reinterpret_cast<sockaddr*>(&address),
                sizeof(address)) == SOCKET_ERROR)
            {
                break;
            }

            server = accept(
                listener, nullptr, nullptr);

            if (server == INVALID_SOCKET)
                break;

            // Klijent ne ceka beskrajno na recv().
            DWORD timeoutMs = 2000;

            if (setsockopt(
                client,
                SOL_SOCKET,
                SO_RCVTIMEO,
                reinterpret_cast<const char*>(
                    &timeoutMs),
                sizeof(timeoutMs)) == SOCKET_ERROR)
            {
                break;
            }

            success = true;
        } while (false);

        closesocket(listener);

        if (!success)
        {
            if (client != INVALID_SOCKET)
                closesocket(client);

            if (server != INVALID_SOCKET)
                closesocket(server);

            client = INVALID_SOCKET;
            server = INVALID_SOCKET;
        }

        return success;
    }

    bool BuildResponse(
        std::uint32_t requestId,
        std::uint8_t* output,
        std::size_t& length)
    {
        // operation = GET_BEST_TERMS, status = OK
        const std::uint8_t payload[] = {
            0, 3, 0, 0
        };

        return Protocol::BuildFrame(
            Protocol::MessageType::RESPONSE,
            requestId,
            payload,
            sizeof(payload),
            output,
            Protocol::MAX_MESSAGE_SIZE,
            length);
    }

    bool ReadExactly(
        SOCKET socket,
        std::uint8_t* output,
        std::size_t bytes)
    {
        std::size_t received = 0;

        while (received < bytes)
        {
            int result = recv(
                socket,
                reinterpret_cast<char*>(
                    output + received),
                static_cast<int>(bytes - received),
                0);

            if (result <= 0)
                return false;

            received +=
                static_cast<std::size_t>(result);
        }

        return true;
    }

    // Stvarni callback koji ce kasnije koristiti
    // ServerMain. TS jedina poziva SendFrame().
    bool TcpSendCallback(
        std::uint64_t connectionId,
        const std::uint8_t* frame,
        std::size_t frameLength,
        void* context)
    {
        ServerCore::ConnectionTable* table =
            static_cast<
            ServerCore::ConnectionTable*>(
                context);

        if (table == nullptr)
            return false;

        return table->SendFrame(
            connectionId, frame, frameLength);
    }

    void TestRealTcpSender()
    {
        ServerCore::ConnectionTable table;

        SOCKET clientA = INVALID_SOCKET;
        SOCKET serverA = INVALID_SOCKET;

        SOCKET clientB = INVALID_SOCKET;
        SOCKET serverB = INVALID_SOCKET;

        bool pairA = OpenTcpPair(
            clientA, serverA);

        bool pairB = OpenTcpPair(
            clientB, serverB);

        Check(
            pairA && pairB,
            "Dva stvarna TCP klijenta povezana");

        std::uint64_t idA = 0;
        std::uint64_t idB = 0;

        bool addedA = pairA &&
            table.Add(serverA, idA);

        bool addedB = pairB &&
            table.Add(serverB, idB);

        // Nakon Add(true), tabela poseduje soket.
        if (!addedA && serverA != INVALID_SOCKET)
            closesocket(serverA);

        if (!addedB && serverB != INVALID_SOCKET)
            closesocket(serverB);

        Check(
            addedA && addedB &&
            idA != 0 && idB != 0 &&
            idA != idB,
            "Svaka konekcija ima jedinstveni ID");

        Check(
            table.GetCount() ==
            static_cast<std::size_t>(
                (addedA ? 1 : 0) +
                (addedB ? 1 : 0)),
            "Tabela tacno broji aktivne konekcije");

        std::uint8_t frame1[
            Protocol::MAX_MESSAGE_SIZE]{};

            std::uint8_t frame2[
                Protocol::MAX_MESSAGE_SIZE]{};

                std::uint8_t frame3[
                    Protocol::MAX_MESSAGE_SIZE]{};

                    std::size_t length1 = 0;
                    std::size_t length2 = 0;
                    std::size_t length3 = 0;

                    bool framesReady =
                        BuildResponse(1, frame1, length1) &&
                        BuildResponse(2, frame2, length2) &&
                        BuildResponse(10, frame3, length3);

                    Check(
                        framesReady,
                        "Pripremljena tri RESPONSE okvira");

                    if (addedA && addedB && framesReady)
                    {
                        ServerCore::Sender sender(
                            &TcpSendCallback, &table);

                        bool started = sender.Start();

                        Check(
                            started,
                            "TS nit povezana sa stvarnim soketima");

                        bool queued = started &&
                            sender.Enqueue(
                                idA, frame1, length1) &&
                            sender.Enqueue(
                                idB, frame3, length3) &&
                            sender.Enqueue(
                                idA, frame2, length2);

                        Check(
                            queued,
                            "Tri odgovora predata TS niti");

                        // Ceka fizicko slanje svih poruka.
                        sender.Stop();

                        Check(
                            queued &&
                            sender.GetSentCount() == 3 &&
                            sender.GetFailedCount() == 0,
                            "TS uspesno poslao tri TCP odgovora");

                        std::uint8_t receivedA[
                            Protocol::MAX_MESSAGE_SIZE]{};

                            std::uint8_t receivedB[
                                Protocol::MAX_MESSAGE_SIZE]{};

                                bool readA = queued &&
                                    ReadExactly(
                                        clientA,
                                        receivedA,
                                        length1 + length2);

                                bool readB = queued &&
                                    ReadExactly(
                                        clientB,
                                        receivedB,
                                        length3);

                                Check(
                                    readA && readB,
                                    "Oba klijenta primila TCP podatke");

                                bool contentA =
                                    readA &&
                                    std::memcmp(
                                        receivedA,
                                        frame1,
                                        length1) == 0 &&
                                    std::memcmp(
                                        receivedA + length1,
                                        frame2,
                                        length2) == 0;

                                bool contentB =
                                    readB &&
                                    std::memcmp(
                                        receivedB,
                                        frame3,
                                        length3) == 0;

                                Check(
                                    contentA && contentB,
                                    "Svi bajtovi i FIFO redosled sacuvani");

                                Check(
                                    table.IsActive(idA) &&
                                    table.IsActive(idB),
                                    "Obe konekcije ostaju aktivne");
                    }

                    if (addedA)
                    {
                        Check(
                            table.Remove(idA),
                            "Uklanjanje prve TCP konekcije");

                        Check(
                            !table.IsActive(idA) &&
                            !table.SendFrame(
                                idA, frame1, length1),
                            "Zastareli connectionId ne moze slati");
                    }

                    // Otvaramo trecu konekciju da bismo
                    // proverili da se stari ID ne koristi.
                    SOCKET clientC = INVALID_SOCKET;
                    SOCKET serverC = INVALID_SOCKET;

                    bool pairC = OpenTcpPair(
                        clientC, serverC);

                    std::uint64_t idC = 0;

                    bool addedC = pairC &&
                        table.Add(serverC, idC);

                    if (!addedC && serverC != INVALID_SOCKET)
                        closesocket(serverC);

                    Check(
                        addedC &&
                        idC != idA &&
                        idC != idB,
                        "Nova konekcija ne koristi stare ID-jeve");

                    if (addedC)
                        table.Remove(idC);

                    if (addedB)
                        table.Remove(idB);

                    Check(
                        table.GetCount() == 0,
                        "Svi serverski soketi oslobodjeni");

                    if (clientA != INVALID_SOCKET)
                        closesocket(clientA);

                    if (clientB != INVALID_SOCKET)
                        closesocket(clientB);

                    if (clientC != INVALID_SOCKET)
                        closesocket(clientC);
    }
}

int RunConnectionTableTests()
{
    failed = 0;

    std::printf(
        "\n--- CONNECTION TABLE TCP TESTOVI ---\n");

    WSADATA wsa{};

    if (WSAStartup(
        MAKEWORD(2, 2),
        &wsa) != 0)
    {
        Check(
            false,
            "WSAStartup za ConnectionTable");

        return failed;
    }

    Check(
        true,
        "WSAStartup za ConnectionTable");

    TestRealTcpSender();

    WSACleanup();

    std::printf(
        "Neuspesnih ConnectionTable testova: %d\n",
        failed);

    return failed;
}
