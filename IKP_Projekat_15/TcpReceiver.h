
#pragma once

#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>

#include "SocketUtils.h"
#include "Protocol.h"
#include "Scheduler.h"
#include "ConnectionTable.h"
#include "SessionRegistry.h"
#include "OperationProcessor.h"
#include "Sender.h"

class TcpReceiver
{
private:
    struct ClientNode;

    ServerCore::Scheduler& scheduler;
    ServerCore::ConnectionTable& connections;
    ServerCore::SessionRegistry& sessions;
    ServerCore::OperationProcessor& processor;

    // TR uzima shared, a TP exclusive lock
    // prilikom odjavljivanja clana.
    SRWLOCK& operationGate;

    SOCKET listener;
    HANDLE workerThread;

    volatile LONG stopRequested;

    CRITICAL_SECTION clientsLock;
    ClientNode* clients;

    static unsigned __stdcall ThreadEntry(
        void* argument);

    void Run();

    void AcceptClients();

    bool ReceiveClient(ClientNode* client);

    bool ProcessFrames(ClientNode* client);

    void CloseClient(ClientNode* client);

public:
    TcpReceiver(
        ServerCore::Scheduler& scheduler,
        ServerCore::ConnectionTable& connections,
        ServerCore::SessionRegistry& sessions,
        ServerCore::OperationProcessor& processor,
        SRWLOCK& operationGate);

    ~TcpReceiver();

    TcpReceiver(const TcpReceiver&) = delete;
    TcpReceiver& operator=(const TcpReceiver&) = delete;

    bool Start(
        const char* address,
        std::uint16_t port);

    void Stop();

    // Kada je clan obrisan, stara konekcija
    // vise ne sme da koristi prethodnu rutu.
    void ClearRouting(
        std::uint64_t connectionId);

    // Dodavanje notifikacije svim aktivnim
    // i povezanim clanovima konkretne grupe.
    std::size_t EnqueueGroupNotification(
        ServerCore::Sender& sender,
        const char* groupName,
        const std::uint8_t* frame,
        std::size_t frameLength);
};
