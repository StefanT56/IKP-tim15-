
#include "SocketUtils.h"
#include "Protocol.h"

#include <cstdio>
#include <cstring>
#include <cstdint>

static int socketFailed = 0;

static void CheckSocket(bool condition, const char* name)
{
    std::printf("[%s] %s\n",
        condition ? "PASS" : "FAIL", name);

    if (!condition)
        ++socketFailed;
}

// Pomocna funkcija samo za testiranje.
// U stvarnom serveru slanje nece blokirati nit.
static bool SendExactly(
    SOCKET socket,
    const std::uint8_t* data,
    std::size_t count)
{
    std::size_t total = 0;

    for (int attempt = 0;
        attempt < 64 && total < count;
        ++attempt)
    {
        if (Net::WaitWritable(socket, 2000)
            != Net::IoStatus::OK)
            return false;

        std::size_t sent = 0;

        Net::IoStatus status = Net::SendSome(
            socket,
            data + total,
            count - total,
            sent);

        if (status == Net::IoStatus::OK)
        {
            if (sent == 0)
                return false;

            total += sent;
        }
        else if (status != Net::IoStatus::WOULD_BLOCK)
        {
            return false;
        }
    }

    return total == count;
}

// Prima tacno trazeni broj bajtova.
// Koristi se samo u lokalnom testu.
static bool ReceiveExactly(
    SOCKET socket,
    std::uint8_t* output,
    std::size_t count)
{
    std::size_t total = 0;

    for (int attempt = 0;
        attempt < 64 && total < count;
        ++attempt)
    {
        if (Net::WaitReadable(socket, 2000)
            != Net::IoStatus::OK)
            return false;

        std::size_t received = 0;

        Net::IoStatus status = Net::ReceiveSome(
            socket,
            output + total,
            count - total,
            received);

        if (status == Net::IoStatus::OK)
        {
            if (received == 0)
                return false;

            total += received;
        }
        else if (status != Net::IoStatus::WOULD_BLOCK)
        {
            return false;
        }
    }

    return total == count;
}

int RunSocketTests()
{
    using namespace Protocol;

    socketFailed = 0;

    std::printf("\n--- WINSOCK2 TCP TESTOVI ---\n");

    // Test 1: Inicijalizacija WinSock2
    bool started = Net::Startup();

    CheckSocket(started,
        "WSAStartup uspesan");

    if (!started)
        return socketFailed;

    SOCKET listener = INVALID_SOCKET;
    SOCKET client = INVALID_SOCKET;
    SOCKET server = INVALID_SOCKET;

    std::uint16_t port = 0;

    // Test 2: Lokalni TCP server
    bool listening = Net::CreateListener(
        "127.0.0.1", 0, listener, port);

    CheckSocket(
        listening && port != 0,
        "TCP listener kreiran");

    if (!listening)
    {
        Net::Cleanup();
        return socketFailed;
    }

    // Test 3: Povezivanje TCP klijenta
    bool connected = Net::ConnectTcp(
        "127.0.0.1", port, client);

    CheckSocket(connected,
        "TCP klijent povezan");

    if (!connected)
    {
        Net::CloseSocket(listener);
        Net::Cleanup();
        return socketFailed;
    }

    // Test 4: select() pre prihvatanja
    CheckSocket(
        Net::WaitReadable(listener, 2000)
        == Net::IoStatus::OK,
        "select otkriva novu konekciju");

    Net::IoStatus accepted =
        Net::AcceptOne(listener, server);

    CheckSocket(
        accepted == Net::IoStatus::OK &&
        server != INVALID_SOCKET,
        "Server prihvata TCP klijenta");

    if (server == INVALID_SOCKET)
    {
        Net::CloseSocket(client);
        Net::CloseSocket(listener);
        Net::Cleanup();
        return socketFailed;
    }

    // Test 5: Neblokirajuci recv bez podataka
    std::uint8_t scratch[64] = {};
    std::size_t received = 0;

    CheckSocket(
        Net::ReceiveSome(
            server, scratch,
            sizeof(scratch), received)
        == Net::IoStatus::WOULD_BLOCK,
        "Recv bez podataka ne blokira");

    // Test 6: Priprema CONNECT poruke
    std::uint8_t payload[128] = {};
    Writer writer(payload, sizeof(payload));

    bool payloadOk =
        writer.PutName("Dispeceri") &&
        writer.PutName("Ana");

    CheckSocket(payloadOk,
        "CONNECT payload pripremljen");

    std::uint8_t frame[256] = {};
    std::size_t frameSize = 0;

    bool frameOk = payloadOk && BuildFrame(
        MessageType::CONNECT,
        19,
        payload,
        writer.Size(),
        frame,
        sizeof(frame),
        frameSize);

    CheckSocket(frameOk,
        "CONNECT binarna poruka kreirana");

    if (frameOk && frameSize > 5)
    {
        // Test 7: Saljemo samo 5 bajtova.
        bool firstPart =
            SendExactly(client, frame, 5) &&
            ReceiveExactly(server, scratch, 5);

        CheckSocket(firstPart,
            "Prvih 5 bajtova preko TCP-a");

        if (firstPart)
        {
            Header header{};
            const std::uint8_t* body = nullptr;
            std::size_t consumed = 0;

            CheckSocket(
                ReadFrame(
                    scratch, 5,
                    header, body, consumed)
                == FrameResult::INCOMPLETE,
                "Delimicna TCP poruka prepoznata");
        }

        // Test 8: Saljemo ostatak poruke.
        bool secondPart =
            SendExactly(
                client,
                frame + 5,
                frameSize - 5) &&
            ReceiveExactly(
                server,
                scratch + 5,
                frameSize - 5);

        CheckSocket(secondPart,
            "Ostatak poruke primljen");

        if (firstPart && secondPart)
        {
            Header header{};
            const std::uint8_t* body = nullptr;
            std::size_t consumed = 0;

            bool complete =
                ReadFrame(
                    scratch,
                    frameSize,
                    header,
                    body,
                    consumed)
                == FrameResult::COMPLETE;

            CheckSocket(
                complete &&
                header.type == MessageType::CONNECT &&
                header.requestId == 19 &&
                consumed == frameSize,
                "Kompletna poruka rekonstruisana");

            if (complete)
            {
                Reader reader(
                    body, header.payloadLength);

                char group[65] = {};
                char name[65] = {};

                CheckSocket(
                    reader.GetName(group, sizeof(group)) &&
                    reader.GetName(name, sizeof(name)) &&
                    reader.AtEnd() &&
                    std::strcmp(group, "Dispeceri") == 0 &&
                    std::strcmp(name, "Ana") == 0,
                    "TCP payload ispravno dekodiran");
            }
        }
    }

    // Test 9: Server priprema dva RESPONSE okvira.
    std::uint8_t responsePayload[4] = {};
    Writer responseWriter(
        responsePayload, sizeof(responsePayload));

    bool responsePayloadOk =
        responseWriter.PutU16(
            static_cast<std::uint16_t>(
                MessageType::CONNECT)) &&
        responseWriter.PutU16(
            static_cast<std::uint16_t>(
                Status::OK));

    std::uint8_t response1[32] = {};
    std::uint8_t response2[32] = {};
    std::size_t response1Size = 0;
    std::size_t response2Size = 0;

    bool responseFramesOk = responsePayloadOk &&
        BuildFrame(
            MessageType::RESPONSE,
            19,
            responsePayload,
            responseWriter.Size(),
            response1,
            sizeof(response1),
            response1Size) &&
        BuildFrame(
            MessageType::RESPONSE,
            20,
            responsePayload,
            responseWriter.Size(),
            response2,
            sizeof(response2),
            response2Size);

    CheckSocket(responseFramesOk,
        "Dva RESPONSE okvira kreirana");

    if (responseFramesOk)
    {
        std::uint8_t combined[64] = {};
        std::uint8_t incoming[64] = {};

        std::memcpy(
            combined,
            response1,
            response1Size);

        std::memcpy(
            combined + response1Size,
            response2,
            response2Size);

        std::size_t totalSize =
            response1Size + response2Size;

        bool transferred =
            SendExactly(server, combined, totalSize) &&
            ReceiveExactly(client, incoming, totalSize);

        CheckSocket(transferred,
            "Server salje dva odgovora klijentu");

        if (transferred)
        {
            Header first{};
            const std::uint8_t* firstBody = nullptr;
            std::size_t firstUsed = 0;

            bool firstOk =
                ReadFrame(
                    incoming,
                    totalSize,
                    first,
                    firstBody,
                    firstUsed)
                == FrameResult::COMPLETE;

            CheckSocket(
                firstOk &&
                first.requestId == 19 &&
                first.type == MessageType::RESPONSE,
                "Prvi odgovor izdvojen");

            if (firstOk)
            {
                Header second{};
                const std::uint8_t* secondBody = nullptr;
                std::size_t secondUsed = 0;

                bool secondOk =
                    ReadFrame(
                        incoming + firstUsed,
                        totalSize - firstUsed,
                        second,
                        secondBody,
                        secondUsed)
                    == FrameResult::COMPLETE;

                CheckSocket(
                    secondOk &&
                    second.requestId == 20 &&
                    firstUsed + secondUsed == totalSize,
                    "Drugi odgovor izdvojen");
            }
        }
    }

    // Test 10: Prekid veze.
    Net::CloseSocket(client);

    bool closeDetected =
        Net::WaitReadable(server, 2000)
        == Net::IoStatus::OK;

    if (closeDetected)
    {
        received = 0;

        closeDetected =
            Net::ReceiveSome(
                server,
                scratch,
                sizeof(scratch),
                received)
            == Net::IoStatus::CLOSED;
    }

    CheckSocket(closeDetected,
        "Server otkriva prekid TCP veze");

    // Test 11: Oslobadjanje resursa
    Net::CloseSocket(server);
    Net::CloseSocket(listener);
    Net::Cleanup();

    CheckSocket(
        client == INVALID_SOCKET &&
        server == INVALID_SOCKET &&
        listener == INVALID_SOCKET,
        "Svi soketi zatvoreni");

    std::printf(
        "Neuspesnih Socket testova: %d\n",
        socketFailed);

    return socketFailed;
}
