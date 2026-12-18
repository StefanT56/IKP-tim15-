
#define FD_SETSIZE 256

#include "TcpReceiver.h"

#include <process.h>
#include <cstdio>
#include <cstring>
#include <new>

namespace
{
    constexpr std::size_t MAX_CLIENTS = 240;
    constexpr DWORD SELECT_TIMEOUT_MS = 200;
}

struct TcpReceiver::ClientNode
{
    SOCKET socket;
    std::uint64_t connectionId;

    std::uint8_t buffer[
        Protocol::MAX_MESSAGE_SIZE];

    std::size_t bufferedBytes;

    char routingGroup[65];
    bool hasRoutingGroup;

    ClientNode* next;
};

TcpReceiver::TcpReceiver(
    ServerCore::Scheduler& schedulerRef,
    ServerCore::ConnectionTable& connectionRef,
    ServerCore::SessionRegistry& sessionRef,
    ServerCore::OperationProcessor& processorRef,
    SRWLOCK& gate)
    : scheduler(schedulerRef),
    connections(connectionRef),
    sessions(sessionRef),
    processor(processorRef),
    operationGate(gate),
    listener(INVALID_SOCKET),
    workerThread(nullptr),
    stopRequested(0),
    clients(nullptr)
{
    InitializeCriticalSection(&clientsLock);
}

TcpReceiver::~TcpReceiver()
{
    Stop();
    DeleteCriticalSection(&clientsLock);
}

unsigned __stdcall TcpReceiver::ThreadEntry(
    void* argument)
{
    TcpReceiver* receiver =
        static_cast<TcpReceiver*>(argument);

    if (receiver != nullptr)
        receiver->Run();

    return 0;
}

bool TcpReceiver::Start(
    const char* address,
    std::uint16_t port)
{
    if (workerThread != nullptr ||
        listener != INVALID_SOCKET ||
        !scheduler.IsValid() ||
        address == nullptr ||
        port == 0)
    {
        return false;
    }

    InterlockedExchange(&stopRequested, 0);

    std::uint16_t actualPort = 0;

    if (!Net::CreateListener(
        address,
        port,
        listener,
        actualPort))
    {
        return false;
    }

    uintptr_t handle = _beginthreadex(
        nullptr,
        0,
        &TcpReceiver::ThreadEntry,
        this,
        0,
        nullptr);

    if (handle == 0)
    {
        closesocket(listener);
        listener = INVALID_SOCKET;

        return false;
    }

    workerThread =
        reinterpret_cast<HANDLE>(handle);

    std::printf(
        "[SERVER] TCP listener: %s:%u\n",
        address,
        static_cast<unsigned>(actualPort));

    return true;
}

void TcpReceiver::Stop()
{
    InterlockedExchange(&stopRequested, 1);

    if (workerThread != nullptr)
    {
        WaitForSingleObject(
            workerThread,
            INFINITE);

        CloseHandle(workerThread);
        workerThread = nullptr;
    }

    if (listener != INVALID_SOCKET)
    {
        closesocket(listener);
        listener = INVALID_SOCKET;
    }
}

void TcpReceiver::AcceptClients()
{
    while (InterlockedCompareExchange(
        &stopRequested, 0, 0) == 0)
    {
        SOCKET accepted = INVALID_SOCKET;

        Net::IoStatus status =
            Net::AcceptOne(listener, accepted);

        if (status == Net::IoStatus::WOULD_BLOCK)
            return;

        if (status != Net::IoStatus::OK)
            return;

        if (connections.GetCount() >= MAX_CLIENTS)
        {
            closesocket(accepted);
            continue;
        }

        ClientNode* node =
            new (std::nothrow) ClientNode{};

        if (node == nullptr)
        {
            closesocket(accepted);
            continue;
        }

        std::uint64_t connectionId = 0;

        // Uspesan Add prenosi vlasnistvo
        // nad soketom na ConnectionTable.
        if (!connections.Add(
            accepted, connectionId))
        {
            closesocket(accepted);
            delete node;
            continue;
        }

        ServerCore::ConnectionSession* session =
            nullptr;

        if (!sessions.Add(
            connectionId,
            static_cast<std::uintptr_t>(accepted),
            session))
        {
            connections.Remove(connectionId);
            delete node;
            continue;
        }

        node->socket = accepted;
        node->connectionId = connectionId;

        node->bufferedBytes = 0;
        node->hasRoutingGroup = false;
        node->routingGroup[0] = '\0';

        EnterCriticalSection(&clientsLock);

        node->next = clients;
        clients = node;

        LeaveCriticalSection(&clientsLock);

        std::printf(
            "[TP] Klijent povezan | conn=%llu\n",
            static_cast<unsigned long long>(
                connectionId));
    }
}

bool TcpReceiver::ProcessFrames(
    ClientNode* client)
{
    while (client->bufferedBytes != 0)
    {
        Protocol::Header header{};

        const std::uint8_t* payload = nullptr;
        std::size_t consumed = 0;

        Protocol::FrameResult result =
            Protocol::ReadFrame(
                client->buffer,
                client->bufferedBytes,
                header,
                payload,
                consumed);

        if (result == Protocol::FrameResult::INCOMPLETE)
            return true;

        if (result != Protocol::FrameResult::COMPLETE ||
            consumed == 0 ||
            consumed > client->bufferedBytes)
        {
            return false;
        }

        char route[65]{};

        if (header.type == Protocol::MessageType::CONNECT)
        {
            // CONNECT nosi groupName i processName.
            // TP cita samo grupu za rasporedjivanje.
            char groupName[65]{};
            char processName[65]{};

            Protocol::Reader reader(
                payload,
                header.payloadLength);

            if (!reader.GetName(
                groupName, sizeof(groupName)) ||
                !reader.GetName(
                    processName, sizeof(processName)) ||
                !reader.AtEnd())
            {
                return false;
            }

            bool validRoute = true;

            EnterCriticalSection(&clientsLock);

            if (client->hasRoutingGroup)
            {
                // Ne dozvoljavamo promenu grupe
                // dok je prethodna ruta aktivna.
                if (std::strcmp(
                    client->routingGroup,
                    groupName) != 0)
                {
                    validRoute = false;
                }
            }
            else
            {
                std::memcpy(
                    client->routingGroup,
                    groupName,
                    std::strlen(groupName) + 1);

                client->hasRoutingGroup = true;
            }

            if (validRoute)
            {
                std::memcpy(
                    route,
                    client->routingGroup,
                    std::strlen(
                        client->routingGroup) + 1);
            }

            LeaveCriticalSection(&clientsLock);

            if (!validRoute)
                return false;
        }
        else
        {
            EnterCriticalSection(&clientsLock);

            bool validRoute =
                client->hasRoutingGroup;

            if (validRoute)
            {
                std::memcpy(
                    route,
                    client->routingGroup,
                    std::strlen(
                        client->routingGroup) + 1);
            }

            LeaveCriticalSection(&clientsLock);

            if (!validRoute)
                return false;
        }

        if (!scheduler.Submit(
            route,
            client->connectionId,
            client->buffer,
            consumed))
        {
            return false;
        }

        std::printf(
            "[TP] Zahtev conn=%llu | grupa=%s"
            " | requestId=%u\n",
            static_cast<unsigned long long>(
                client->connectionId),
            route,
            static_cast<unsigned>(
                header.requestId));

        std::size_t remaining =
            client->bufferedBytes - consumed;

        if (remaining > 0)
        {
            std::memmove(
                client->buffer,
                client->buffer + consumed,
                remaining);
        }

        client->bufferedBytes = remaining;
    }

    return true;
}

bool TcpReceiver::ReceiveClient(
    ClientNode* client)
{
    if (client->bufferedBytes >=
        Protocol::MAX_MESSAGE_SIZE)
    {
        return false;
    }

    std::size_t received = 0;

    Net::IoStatus status = Net::ReceiveSome(
        client->socket,
        client->buffer + client->bufferedBytes,
        Protocol::MAX_MESSAGE_SIZE -
        client->bufferedBytes,
        received);

    if (status == Net::IoStatus::WOULD_BLOCK)
        return true;

    if (status != Net::IoStatus::OK ||
        received == 0)
    {
        return false;
    }

    client->bufferedBytes += received;

    return ProcessFrames(client);
}

void TcpReceiver::CloseClient(
    ClientNode* client)
{
    if (client == nullptr)
        return;

    const std::uint64_t id =
        client->connectionId;

    // Od ovog trenutka TR ne prihvata
    // nove zahteve za ovu sesiju.
    sessions.MarkClosed(id);

    // Zatvaranje je sinhronizovano sa TS
    // putem ConnectionTable brave.
    connections.Remove(id);

    ServerCore::ConnectionSession* session =
        sessions.FindAny(id);

    if (session != nullptr)
    {
        // Cekamo da se zavrse sve aktivne
        // poslovne operacije pre Disconnect.
        AcquireSRWLockExclusive(&operationGate);

        processor.Disconnect(*session);

        ReleaseSRWLockExclusive(&operationGate);
    }

    std::printf(
        "[TP] Klijent prekinuo vezu | conn=%llu\n",
        static_cast<unsigned long long>(id));

    delete client;
}

void TcpReceiver::ClearRouting(
    std::uint64_t connectionId)
{
    EnterCriticalSection(&clientsLock);

    ClientNode* node = clients;

    while (node != nullptr)
    {
        if (node->connectionId == connectionId)
        {
            node->hasRoutingGroup = false;
            node->routingGroup[0] = '\0';
            break;
        }

        node = node->next;
    }

    LeaveCriticalSection(&clientsLock);
}

std::size_t TcpReceiver::EnqueueGroupNotification(
    ServerCore::Sender& sender,
    const char* groupName,
    const std::uint8_t* frame,
    std::size_t frameLength)
{
    if (groupName == nullptr ||
        frame == nullptr ||
        frameLength == 0)
    {
        return 0;
    }

    std::size_t acceptedCount = 0;

    EnterCriticalSection(&clientsLock);

    ClientNode* node = clients;

    while (node != nullptr)
    {
        if (node->hasRoutingGroup &&
            std::strcmp(
                node->routingGroup,
                groupName) == 0)
        {
            ServerCore::ConnectionSession* session =
                sessions.FindActive(
                    node->connectionId);

            // PENDING, odjavljeni i obrisani
            // clanovi ne dobijaju notifikaciju.
            if (session != nullptr &&
                session->IsConnected())
            {
                if (sender.Enqueue(
                    node->connectionId,
                    frame,
                    frameLength))
                {
                    ++acceptedCount;
                }
            }
        }

        node = node->next;
    }

    LeaveCriticalSection(&clientsLock);

    return acceptedCount;
}

void TcpReceiver::Run()
{
    std::printf("[TP] Prijemna nit pokrenuta.\n");

    while (InterlockedCompareExchange(
        &stopRequested, 0, 0) == 0)
    {
        fd_set readSet;
        FD_ZERO(&readSet);

        FD_SET(listener, &readSet);

        // Samo TP menja povezanu listu
        // klijenata. Radnici smeju samo
        // da promene rutiranje uz clientsLock.
        ClientNode* node = clients;

        while (node != nullptr)
        {
            FD_SET(node->socket, &readSet);
            node = node->next;
        }

        timeval timeout{};
        timeout.tv_sec = 0;
        timeout.tv_usec =
            static_cast<long>(
                SELECT_TIMEOUT_MS * 1000);

        int ready = select(
            0,
            &readSet,
            nullptr,
            nullptr,
            &timeout);

        if (ready == SOCKET_ERROR)
            break;

        if (ready == 0)
            continue;

        if (FD_ISSET(listener, &readSet))
            AcceptClients();

        ClientNode* previous = nullptr;
        ClientNode* current = clients;

        while (current != nullptr)
        {
            ClientNode* next = current->next;

            bool keep = true;

            if (FD_ISSET(current->socket, &readSet))
                keep = ReceiveClient(current);

            if (!keep)
            {
                EnterCriticalSection(&clientsLock);

                if (previous == nullptr)
                    clients = next;
                else
                    previous->next = next;

                LeaveCriticalSection(&clientsLock);

                CloseClient(current);
            }
            else
            {
                previous = current;
            }

            current = next;
        }
    }

    // Uredno zatvaranje svih klijenata.
    while (clients != nullptr)
    {
        EnterCriticalSection(&clientsLock);

        ClientNode* node = clients;
        clients = node->next;

        LeaveCriticalSection(&clientsLock);

        CloseClient(node);
    }

    if (listener != INVALID_SOCKET)
    {
        closesocket(listener);
        listener = INVALID_SOCKET;
    }

    std::printf("[TP] Prijemna nit zavrsena.\n");
}
