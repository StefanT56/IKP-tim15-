
#define WIN32_LEAN_AND_MEAN

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <process.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>

#include "ClientProtocol.h"

#pragma comment(lib, "Ws2_32.lib")

namespace
{
    constexpr const char* SERVER_IP = "127.0.0.1";
    constexpr unsigned short SERVER_PORT = 54000;

    struct ClientState
    {
        SOCKET socket = INVALID_SOCKET;
        HANDLE receiverThread = nullptr;

        volatile LONG running = 0;

        std::uint32_t nextRequestId = 1;

        CRITICAL_SECTION printLock;
    };

    bool IsRunning(ClientState& client)
    {
        return InterlockedCompareExchange(
            &client.running,
            0,
            0) != 0;
    }

    bool ReceiveExactly(
        SOCKET socket,
        std::uint8_t* output,
        std::size_t count)
    {
        std::size_t received = 0;

        while (received < count)
        {
            int result = recv(
                socket,
                reinterpret_cast<char*>(
                    output + received),
                static_cast<int>(
                    count - received),
                0);

            if (result <= 0)
                return false;

            received +=
                static_cast<std::size_t>(result);
        }

        return true;
    }

    bool SendExactly(
        SOCKET socket,
        const std::uint8_t* bytes,
        std::size_t count)
    {
        std::size_t sent = 0;

        while (sent < count)
        {
            int result = send(
                socket,
                reinterpret_cast<const char*>(
                    bytes + sent),
                static_cast<int>(
                    count - sent),
                0);

            if (result <= 0)
                return false;

            sent +=
                static_cast<std::size_t>(result);
        }

        return true;
    }

    unsigned __stdcall ReceiverThreadEntry(
        void* argument)
    {
        ClientState* client =
            static_cast<ClientState*>(argument);

        if (client == nullptr)
            return 1;

        while (IsRunning(*client))
        {
            std::uint8_t header[
                ClientProtocol::HEADER_SIZE]{};

                if (!ReceiveExactly(
                    client->socket,
                    header,
                    sizeof(header)))
                {
                    break;
                }

                ClientProtocol::IncomingFrame frame{};

                if (!ClientProtocol::ParseHeader(
                    header,
                    frame))
                {
                    EnterCriticalSection(
                        &client->printLock);

                    std::printf(
                        "\n[CLIENT] Server je poslao "
                        "nevalidan okvir.\n");

                    LeaveCriticalSection(
                        &client->printLock);

                    break;
                }

                if (frame.payloadLength != 0 &&
                    !ReceiveExactly(
                        client->socket,
                        frame.payload,
                        frame.payloadLength))
                {
                    break;
                }

                EnterCriticalSection(
                    &client->printLock);

                ClientProtocol::PrintIncoming(frame);

                std::fflush(stdout);

                LeaveCriticalSection(
                    &client->printLock);
        }

        bool wasRunning = IsRunning(*client);

        InterlockedExchange(
            &client->running,
            0);

        if (wasRunning)
        {
            EnterCriticalSection(
                &client->printLock);

            std::printf(
                "\n[CLIENT] Veza sa serverom "
                "je prekinuta.\n");

            LeaveCriticalSection(
                &client->printLock);
        }

        return 0;
    }

    bool ReadLine(
        const char* prompt,
        char* output,
        std::size_t capacity)
    {
        if (output == nullptr || capacity < 2)
            return false;

        std::printf("%s", prompt);
        std::fflush(stdout);

        if (std::fgets(
            output,
            static_cast<int>(capacity),
            stdin) == nullptr)
        {
            return false;
        }

        char* newline =
            std::strchr(output, '\n');

        if (newline != nullptr)
        {
            *newline = '\0';
        }
        else if (
            std::strlen(output) == capacity - 1)
        {
            int ch = 0;

            while (
                (ch = std::getchar()) != '\n' &&
                ch != EOF)
            {
            }

            std::printf("Predugacak unos.\n");
            return false;
        }

        std::size_t len = std::strlen(output);

        if (len != 0 &&
            output[len - 1] == '\r')
        {
            output[len - 1] = '\0';
        }

        return true;
    }

    bool ReadNumber(
        const char* prompt,
        long minValue,
        long maxValue,
        long& result)
    {
        char buffer[80]{};

        if (!ReadLine(
            prompt,
            buffer,
            sizeof(buffer)))
        {
            return false;
        }

        char* end = nullptr;

        long value =
            std::strtol(buffer, &end, 10);

        if (end == buffer ||
            *end != '\0' ||
            value < minValue ||
            value > maxValue)
        {
            std::printf(
                "Unesi broj od %ld do %ld.\n",
                minValue,
                maxValue);

            return false;
        }

        result = value;
        return true;
    }

    bool SendRequest(
        ClientState& client,
        std::uint16_t operation,
        const std::uint8_t* payload,
        std::size_t payloadLength)
    {
        std::uint8_t frame[
            ClientProtocol::MAX_FRAME]{};

            std::size_t length = 0;

            std::uint32_t id =
                client.nextRequestId;

            if (!ClientProtocol::BuildRequest(
                operation,
                id,
                payload,
                payloadLength,
                frame,
                sizeof(frame),
                length))
            {
                std::printf(
                    "[CLIENT] Nije moguce "
                    "formirati zahtev.\n");

                return false;
            }

            if (!SendExactly(
                client.socket,
                frame,
                length))
            {
                std::printf(
                    "[CLIENT] Greska pri slanju "
                    "TCP zahteva.\n");

                InterlockedExchange(
                    &client.running,
                    0);

                return false;
            }

            client.nextRequestId =
                (id == 0xffffffffu)
                ? 1
                : id + 1;

            std::printf(
                "[CLIENT] Poslat zahtev "
                "| type=%u | requestId=%u\n",
                static_cast<unsigned>(operation),
                static_cast<unsigned>(id));

            return true;
    }

    bool ExecuteOperation(
        ClientState& client,
        long option)
    {
        std::uint8_t payload[
            ClientProtocol::MAX_PAYLOAD]{};

            std::size_t payloadLength = 0;

            // CONNECT
            if (option == 1)
            {
                char groupName[128]{};
                char processName[128]{};

                if (!ReadLine(
                    "Naziv grupe: ",
                    groupName,
                    sizeof(groupName)) ||
                    !ReadLine(
                        "Ime clana (processName): ",
                        processName,
                        sizeof(processName)))
                {
                    return true;
                }

                if (!ClientProtocol::BuildConnectPayload(
                    groupName,
                    processName,
                    payload,
                    sizeof(payload),
                    payloadLength))
                {
                    std::printf(
                        "Ime grupe/clana mora "
                        "imati 1-64 bajta.\n");

                    return true;
                }

                return SendRequest(
                    client,
                    ClientProtocol::CONNECT,
                    payload,
                    payloadLength);
            }

            // ADD i DELETE_MEMBER
            if (option == 2 || option == 5)
            {
                char memberName[128]{};

                if (!ReadLine(
                    option == 2
                    ? "Ime novog clana: "
                    : "Ime clana za brisanje: ",
                    memberName,
                    sizeof(memberName)))
                {
                    return true;
                }

                if (!ClientProtocol::BuildNamePayload(
                    memberName,
                    payload,
                    sizeof(payload),
                    payloadLength))
                {
                    std::printf(
                        "Ime clana mora imati "
                        "1-64 bajta.\n");

                    return true;
                }

                std::uint16_t op =
                    option == 2
                    ? ClientProtocol::ADD
                    : ClientProtocol::DELETE_MEMBER;

                return SendRequest(
                    client,
                    op,
                    payload,
                    payloadLength);
            }

            // SEND_TERMS
            if (option == 3)
            {
                long countValue = 0;

                if (!ReadNumber(
                    "Broj termina (0-1000): ",
                    0,
                    1000,
                    countValue))
                {
                    return true;
                }

                int terms[
                    ClientProtocol::MAX_TERMS]{};

                    for (long i = 0;
                        i < countValue;
                        ++i)
                    {
                        char prompt[64]{};

                        std::snprintf(
                            prompt,
                            sizeof(prompt),
                            "Termin %ld (0-999): ",
                            i + 1);

                        long termValue = 0;

                        if (!ReadNumber(
                            prompt,
                            0,
                            999,
                            termValue))
                        {
                            return true;
                        }

                        terms[i] =
                            static_cast<int>(termValue);
                    }

                    if (!ClientProtocol::BuildTermsPayload(
                        terms,
                        static_cast<std::size_t>(
                            countValue),
                        payload,
                        sizeof(payload),
                        payloadLength))
                    {
                        std::printf(
                            "Nevalidni termini.\n");

                        return true;
                    }

                    return SendRequest(
                        client,
                        ClientProtocol::SEND_TERMS,
                        payload,
                        payloadLength);
            }

            // GET_BEST_TERMS
            if (option == 4)
            {
                return SendRequest(
                    client,
                    ClientProtocol::GET_BEST_TERMS,
                    nullptr,
                    0);
            }

            return true;
    }

    void PrintMenu()
    {
        std::printf(
            "\n===== IKP TASK MANAGEMENT CLIENT =====\n");

        std::printf(
            "1 - CONNECT (grupa i processName)\n");

        std::printf(
            "2 - ADD (dodaj clana)\n");

        std::printf(
            "3 - SEND_TERMS (izbor termina)\n");

        std::printf(
            "4 - GET_BEST_TERMS\n");

        std::printf(
            "5 - DELETE_MEMBER\n");

        std::printf(
            "0 - Izlaz\n");
    }
}

int main()
{
    WSADATA wsa{};

    if (WSAStartup(
        MAKEWORD(2, 2),
        &wsa) != 0)
    {
        std::printf(
            "WSAStartup neuspesan.\n");

        return 1;
    }

    ClientState client{};

    InitializeCriticalSection(
        &client.printLock);

    client.socket = socket(
        AF_INET,
        SOCK_STREAM,
        IPPROTO_TCP);

    if (client.socket == INVALID_SOCKET)
    {
        std::printf(
            "Ne mogu da kreiram TCP soket.\n");

        DeleteCriticalSection(
            &client.printLock);

        WSACleanup();

        return 1;
    }

    sockaddr_in endpoint{};

    endpoint.sin_family = AF_INET;

    endpoint.sin_port =
        htons(SERVER_PORT);

    if (InetPtonA(
        AF_INET,
        SERVER_IP,
        &endpoint.sin_addr) != 1 ||
        connect(
            client.socket,
            reinterpret_cast<const sockaddr*>(
                &endpoint),
            sizeof(endpoint)) == SOCKET_ERROR)
    {
        std::printf(
            "Nema konekcije na %s:%u. "
            "Pokreni server.\n",
            SERVER_IP,
            static_cast<unsigned>(SERVER_PORT));

        closesocket(client.socket);

        DeleteCriticalSection(
            &client.printLock);

        WSACleanup();

        return 1;
    }

    // Ogranicenje blokirajuceg slanja.
    // Prijem radi posebna nit.
    DWORD sendTimeout = 5000;

    setsockopt(
        client.socket,
        SOL_SOCKET,
        SO_SNDTIMEO,
        reinterpret_cast<const char*>(
            &sendTimeout),
        sizeof(sendTimeout));

    InterlockedExchange(
        &client.running,
        1);

    uintptr_t handle = _beginthreadex(
        nullptr,
        0,
        &ReceiverThreadEntry,
        &client,
        0,
        nullptr);

    if (handle == 0)
    {
        std::printf(
            "Nije moguce pokrenuti "
            "prijemnu nit.\n");

        shutdown(
            client.socket,
            SD_BOTH);

        closesocket(client.socket);

        DeleteCriticalSection(
            &client.printLock);

        WSACleanup();

        return 1;
    }

    client.receiverThread =
        reinterpret_cast<HANDLE>(handle);

    std::printf(
        "[CLIENT] Povezan na %s:%u\n",
        SERVER_IP,
        static_cast<unsigned>(SERVER_PORT));

    std::printf(
        "[CLIENT] Odgovori i notifikacije "
        "stizu automatski.\n");

    while (IsRunning(client))
    {
        PrintMenu();

        long option = -1;

        if (!ReadNumber(
            "Izbor: ",
            0,
            5,
            option))
        {
            if (std::feof(stdin))
                break;

            continue;
        }

        if (option == 0)
            break;

        if (!ExecuteOperation(
            client,
            option))
        {
            break;
        }
    }

    // Gasenje:
    // 1. Signaliziramo kraj rada.
    // 2. shutdown prekida blokirani recv.
    // 3. Cekamo kraj prijemne niti.
    // 4. Zatvaramo soket i handle.

    InterlockedExchange(
        &client.running,
        0);

    shutdown(
        client.socket,
        SD_BOTH);

    WaitForSingleObject(
        client.receiverThread,
        INFINITE);

    CloseHandle(
        client.receiverThread);

    closesocket(
        client.socket);

    DeleteCriticalSection(
        &client.printLock);

    WSACleanup();

    std::printf(
        "[CLIENT] Uredno zatvoren.\n");

    return 0;
}
