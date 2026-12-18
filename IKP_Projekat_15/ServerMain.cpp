
#include <winsock2.h>
#include <windows.h>

#include <cstdio>
#include <cstdint>
#include <cstddef>

#include "SocketUtils.h"
#include "Protocol.h"
#include "Scheduler.h"
#include "WorkerPool.h"
#include "OperationProcessor.h"
#include "Sender.h"
#include "ConnectionTable.h"
#include "SessionRegistry.h"
#include "TcpReceiver.h"

namespace
{
    constexpr std::uint16_t SERVER_PORT = 54000;
    constexpr std::size_t TERM_COUNT = 1000;
    constexpr std::size_t WORKER_COUNT = 4;

    struct ServerRuntime;

    void HandleRequest(
        const ServerCore::ScheduledRequest& request,
        void* context);

    // TS je jedina nit koja poziva
    // ovu funkciju za fizicko slanje.
    bool SendTcpFrame(
        std::uint64_t connectionId,
        const std::uint8_t* frame,
        std::size_t frameLength,
        void* context)
    {
        ServerCore::ConnectionTable* table =
            static_cast<
            ServerCore::ConnectionTable*>(context);

        if (table == nullptr)
            return false;

        return table->SendFrame(
            connectionId,
            frame,
            frameLength);
    }

    struct ServerRuntime
    {
        // Shared = poslovna obrada.
        // Exclusive = prekid clanske sesije.
        SRWLOCK operationGate;

        ServerCore::SessionRegistry sessions;
        ServerCore::ConnectionTable connections;
        ServerCore::OperationProcessor processor;
        ServerCore::Sender sender;

        ServerCore::Scheduler scheduler;
        ServerCore::WorkerPool workers;

        TcpReceiver receiver;

        ServerRuntime()
            : processor(TERM_COUNT),
            sender(&SendTcpFrame, &connections),
            workers(
                scheduler,
                &HandleRequest,
                this),
            receiver(
                scheduler,
                connections,
                sessions,
                processor,
                operationGate)
        {
            InitializeSRWLock(&operationGate);
        }

        ServerRuntime(const ServerRuntime&) = delete;

        ServerRuntime& operator=(
            const ServerRuntime&) = delete;
    };

    void HandleRequest(
        const ServerCore::ScheduledRequest& request,
        void* context)
    {
        ServerRuntime* server =
            static_cast<ServerRuntime*>(context);

        if (server == nullptr)
            return;

        // Vec zapocete obrade mogu da se
        // zavrse pre odjave TCP sesije.
        AcquireSRWLockShared(
            &server->operationGate);

        ServerCore::ConnectionSession* session =
            server->sessions.FindActive(
                request.connectionId);

        if (session == nullptr)
        {
            ReleaseSRWLockShared(
                &server->operationGate);

            return;
        }

        ServerCore::OperationOutcome outcome{};

        bool processed =
            server->processor.ProcessFrame(
                *session,
                request.frame,
                request.frameLength,
                outcome);

        if (!processed)
        {
            std::printf(
                "[TR] Neuspesna obrada | conn=%llu\n",
                static_cast<unsigned long long>(
                    request.connectionId));

            ReleaseSRWLockShared(
                &server->operationGate);

            return;
        }

        // DELETE moze obrisati clana
        // koji je jos povezan preko drugog TCP-a.
        if (outcome.deletedWasConnected &&
            outcome.deletedSessionId != 0)
        {
            ServerCore::ConnectionSession* deleted =
                server->sessions.FindAny(
                    outcome.deletedSessionId);

            if (deleted != nullptr)
            {
                // Clan je vec uklonjen iz GroupCore.
                // Ovde cistimo serversku sesiju.
                server->processor.Disconnect(*deleted);
            }

            // Stara TCP konekcija ostaje otvorena,
            // ali vise ne pripada grupi.
            server->receiver.ClearRouting(
                outcome.deletedSessionId);
        }

        // RESPONSE se prvo stavlja u TS red.
        bool queued =
            server->sender.Enqueue(
                request.connectionId,
                outcome.responseFrame,
                outcome.responseLength);

        if (!queued)
        {
            std::printf(
                "[TR] RESPONSE nije dodat u TS red"
                " | conn=%llu\n",
                static_cast<unsigned long long>(
                    request.connectionId));
        }

        std::size_t notified = 0;

        if (outcome.hasNotification)
        {
            notified =
                server->receiver.EnqueueGroupNotification(
                    server->sender,
                    outcome.notificationGroup,
                    outcome.notificationFrame,
                    outcome.notificationLength);
        }

        std::printf(
            "[TR/OZ] conn=%llu | grupa=%s"
            " | status=%u | odgovor=%s"
            " | notifikacija=%zu\n",
            static_cast<unsigned long long>(
                request.connectionId),
            request.groupName,
            static_cast<unsigned>(
                outcome.status),
            queued ? "DA" : "NE",
            notified);

        ReleaseSRWLockShared(
            &server->operationGate);
    }
}

int main()
{
    if (!Net::Startup())
    {
        std::printf(
            "[SERVER] WSAStartup neuspesan.\n");

        return 1;
    }

    int exitCode = 0;

    {
        ServerRuntime server;

        bool valid =
            server.scheduler.IsValid() &&
            server.processor.IsValid() &&
            server.sender.IsValid();

        if (!valid)
        {
            std::printf(
                "[SERVER] Inicijalizacija neuspesna.\n");

            exitCode = 1;
        }
        else if (!server.sender.Start())
        {
            std::printf(
                "[SERVER] TS nije pokrenut.\n");

            exitCode = 1;
        }
        else if (!server.workers.Start(WORKER_COUNT))
        {
            std::printf(
                "[SERVER] TR niti nisu pokrenute.\n");

            exitCode = 1;
        }
        else if (!server.receiver.Start(
            "127.0.0.1",
            SERVER_PORT))
        {
            std::printf(
                "[SERVER] TCP prijem nije pokrenut.\n");

            exitCode = 1;
        }
        else
        {
            std::printf(
                "\n[SERVER] SERVIS POKRENUT\n"
                "Adresa: 127.0.0.1\n"
                "Port: %u\n"
                "Broj TR niti: %zu\n"
                "Broj termina: %zu\n\n"
                "Pritisni ENTER za gasenje.\n\n",
                static_cast<unsigned>(SERVER_PORT),
                WORKER_COUNT,
                TERM_COUNT);

            std::getchar();
        }

        // Redosled gasenja:
        // 1. TP zaustavlja prijem i zatvara TCP.
        // 2. TR zavrsava zapocete obrade.
        // 3. TS obradjuje preostale poruke.
        // 4. Destruktori oslobadjaju memoriju.
        server.receiver.Stop();
        server.workers.Stop();
        server.sender.Stop();

        std::printf(
            "\n[SERVER] Gasenje zavrseno.\n"
            "Grupe: %zu\n"
            "Aktivne sesije: %zu\n"
            "TS uspesna slanja: %zu\n"
            "TS neuspesna slanja: %zu\n",
            server.processor.GetGroupCount(),
            server.sessions.GetActiveCount(),
            server.sender.GetSentCount(),
            server.sender.GetFailedCount());
    }

    Net::Cleanup();

    return exitCode;
}
