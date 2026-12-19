
#include "Sender.h"
#include "Protocol.h"

#include <windows.h>
#include <process.h>
#include <cstdint>
#include <cstdio>

namespace
{
    int senderFailures = 0;

    void CheckSender(
        bool condition,
        const char* name)
    {
        std::printf("[%s] %s\n",
            condition ? "PASS" : "FAIL",
            name);

        if (!condition)
            ++senderFailures;
    }

    struct SenderTestContext
    {
        volatile LONG activeCallbacks = 0;

        DWORD senderThreadId = 0;

        bool concurrentCallbacks = false;
        bool differentSenderThreads = false;
        bool invalidFrame = false;
        bool wrongOrder = false;

        int received[4] = {};
        int callbackCount = 0;
        int simulatedFailures = 0;
    };

    bool MakeResponseFrame(
        std::uint32_t requestId,
        std::uint8_t* frame,
        std::size_t& frameLength)
    {
        // RESPONSE:
        // originalOperation = GET_BEST_TERMS (3)
        // status = OK (0)
        const std::uint8_t payload[] = {
            0, 3, 0, 0
        };

        return Protocol::BuildFrame(
            Protocol::MessageType::RESPONSE,
            requestId,
            payload,
            sizeof(payload),
            frame,
            Protocol::MAX_MESSAGE_SIZE,
            frameLength);
    }

    bool TestSendCallback(
        std::uint64_t connectionId,
        const std::uint8_t* frame,
        std::size_t frameLength,
        void* userContext)
    {
        SenderTestContext* context =
            static_cast<SenderTestContext*>(
                userContext);

        LONG active = InterlockedIncrement(
            &context->activeCallbacks);

        if (active > 1)
            context->concurrentCallbacks = true;

        DWORD currentThreadId =
            GetCurrentThreadId();

        if (context->senderThreadId == 0)
        {
            context->senderThreadId =
                currentThreadId;
        }
        else if (context->senderThreadId !=
            currentThreadId)
        {
            context->differentSenderThreads = true;
        }

        Protocol::Header header{};
        const std::uint8_t* payload = nullptr;
        std::size_t consumed = 0;

        bool valid =
            Protocol::ReadFrame(
                frame,
                frameLength,
                header,
                payload,
                consumed)
            == Protocol::FrameResult::COMPLETE &&
            consumed == frameLength &&
            header.type ==
            Protocol::MessageType::RESPONSE &&
            header.payloadLength == 4;

        if (!valid)
            context->invalidFrame = true;

        if (connectionId >= 101 &&
            connectionId <= 104)
        {
            int index = static_cast<int>(
                connectionId - 101);

            int expected =
                context->received[index] + 1;

            if (!valid ||
                header.requestId !=
                static_cast<std::uint32_t>(
                    expected))
            {
                context->wrongOrder = true;
            }

            ++context->received[index];
        }

        ++context->callbackCount;

        // Simulacija rada mreznog sloja.
        Sleep(1);

        // Konekcija 900 simulira neuspesno slanje.
        bool success = connectionId != 900;

        if (!success)
            ++context->simulatedFailures;

        InterlockedDecrement(
            &context->activeCallbacks);

        return success;
    }

    struct ProducerArgs
    {
        ServerCore::Sender* sender = nullptr;
        std::uint64_t connectionId = 0;
        bool success = true;
    };

    unsigned __stdcall ProducerThread(
        void* argument)
    {
        ProducerArgs* args =
            static_cast<ProducerArgs*>(argument);

        // Svaka nit ima sopstvenu konekciju
        // i salje 50 zahteva redom.
        for (std::uint32_t i = 1;
            i <= 50;
            ++i)
        {
            std::uint8_t frame[
                Protocol::MAX_MESSAGE_SIZE]{};

                std::size_t length = 0;

                bool prepared =
                    MakeResponseFrame(
                        i, frame, length);

                if (!prepared ||
                    !args->sender->Enqueue(
                        args->connectionId,
                        frame,
                        length))
                {
                    args->success = false;
                    break;
                }
        }

        return 0;
    }

    void TestConfiguration()
    {
        SenderTestContext context{};
        ServerCore::Sender sender(
            &TestSendCallback,
            &context);

        CheckSender(
            sender.IsValid(),
            "TS red uspesno inicijalizovan");

        std::uint8_t frame[
            Protocol::MAX_MESSAGE_SIZE]{};

            std::size_t length = 0;

            bool prepared =
                MakeResponseFrame(1, frame, length);

            CheckSender(
                prepared,
                "Binarni RESPONSE pripremljen");

            CheckSender(
                !sender.Enqueue(101, frame, length),
                "Pre pokretanja TS odbija poruke");

            CheckSender(
                sender.Start(),
                "Pokrenuta jedna TS nit");

            CheckSender(
                !sender.Start(),
                "Dvostruko pokretanje TS odbijeno");

            CheckSender(
                !sender.Enqueue(0, frame, length),
                "Nulti connectionId odbijen");

            CheckSender(
                !sender.Enqueue(101, nullptr, length),
                "Null poruka odbijena");

            CheckSender(
                !sender.Enqueue(
                    101, frame,
                    Protocol::MAX_MESSAGE_SIZE + 1),
                "Prevelika poruka odbijena");

            CheckSender(
                !sender.Enqueue(
                    101, frame, length - 1),
                "Nepotpun okvir odbijen");

            CheckSender(
                sender.Enqueue(101, frame, length),
                "Validan odgovor dodat u TS red");

            sender.Stop();

            CheckSender(
                sender.GetPendingCount() == 0 &&
                sender.GetSentCount() == 1 &&
                sender.GetFailedCount() == 0,
                "Stop zavrsava prethodno dodatu poruku");

            CheckSender(
                context.callbackCount == 1 &&
                context.received[0] == 1,
                "TS isporucio tacno jednu poruku");

            CheckSender(
                !sender.Enqueue(101, frame, length),
                "Posle Stop novi zahtevi se odbijaju");

            CheckSender(
                !sender.Start(),
                "Zaustavljena TS se ne pokrece ponovo");

            sender.Stop();

            CheckSender(
                sender.GetSentCount() == 1,
                "Ponovljeni Stop je bezbedan");
    }

    void TestConcurrentProducers()
    {
        SenderTestContext context{};

        ServerCore::Sender sender(
            &TestSendCallback,
            &context);

        bool started = sender.Start();

        CheckSender(
            started,
            "TS pokrenut za paralelni test");

        if (!started)
            return;

        HANDLE threads[4] = {};

        ProducerArgs args[4]{};

        bool allCreated = true;
        int createdCount = 0;

        // Cetiri nezavisne niti proizvode
        // ukupno 200 binarnih odgovora.
        for (int i = 0; i < 4; ++i)
        {
            args[i].sender = &sender;
            args[i].connectionId =
                static_cast<std::uint64_t>(
                    101 + i);

            uintptr_t handle = _beginthreadex(
                nullptr,
                0,
                &ProducerThread,
                &args[i],
                0,
                nullptr);

            if (handle == 0)
            {
                allCreated = false;
                break;
            }

            threads[i] =
                reinterpret_cast<HANDLE>(handle);

            ++createdCount;
        }

        CheckSender(
            allCreated,
            "Kreirane 4 proizvodjacke niti");

        // Cekamo da svi proizvodjaci
        // zavrse upisivanje u red.
        for (int i = 0;
            i < createdCount;
            ++i)
        {
            WaitForSingleObject(
                threads[i],
                INFINITE);

            CloseHandle(threads[i]);
        }

        bool allSubmitted = allCreated;

        for (int i = 0; i < 4; ++i)
        {
            if (allCreated && !args[i].success)
                allSubmitted = false;
        }

        CheckSender(
            allSubmitted,
            "Proizvodjaci dodali svih 200 poruka");

        // TS mora obraditi sve vec primljene
        // poruke pre zavrsetka.
        sender.Stop();

        CheckSender(
            sender.GetPendingCount() == 0,
            "TS red prazan nakon Stop");

        CheckSender(
            allSubmitted &&
            sender.GetSentCount() == 200 &&
            sender.GetFailedCount() == 0,
            "Svih 200 odgovora isporuceno");

        CheckSender(
            allSubmitted &&
            context.callbackCount == 200 &&
            context.received[0] == 50 &&
            context.received[1] == 50 &&
            context.received[2] == 50 &&
            context.received[3] == 50,
            "Svaka konekcija dobila po 50 odgovora");

        CheckSender(
            !context.wrongOrder,
            "FIFO redosled unutar svake konekcije");

        CheckSender(
            !context.invalidFrame,
            "Svi binarni okviri ostali nepromenjeni");

        CheckSender(
            !context.concurrentCallbacks &&
            !context.differentSenderThreads &&
            context.senderThreadId != 0,
            "Sve send operacije izvrsava samo TS nit");
    }

    void TestSendFailure()
    {
        SenderTestContext context{};

        ServerCore::Sender sender(
            &TestSendCallback,
            &context);

        bool started = sender.Start();

        CheckSender(
            started,
            "TS pokrenut za neuspesno slanje");

        if (!started)
            return;

        std::uint8_t frame[
            Protocol::MAX_MESSAGE_SIZE]{};

            std::size_t length = 0;

            bool prepared =
                MakeResponseFrame(1, frame, length);

            bool submitted = prepared &&
                sender.Enqueue(101, frame, length) &&
                sender.Enqueue(900, frame, length) &&
                sender.Enqueue(102, frame, length);

            CheckSender(
                submitted,
                "Dodate dve uspesne i jedna neuspesna poruka");

            sender.Stop();

            CheckSender(
                submitted &&
                sender.GetSentCount() == 2 &&
                sender.GetFailedCount() == 1,
                "Neuspesno slanje se pravilno evidentira");

            CheckSender(
                context.callbackCount == 3 &&
                context.simulatedFailures == 1,
                "Neuspeh ne zaustavlja obradu ostalih poruka");

            CheckSender(
                sender.GetPendingCount() == 0,
                "Red prazan i posle neuspesnog slanja");
    }
}

int RunSenderTests()
{
    senderFailures = 0;

    std::printf(
        "\n--- SENDER (TS) TESTOVI ---\n");

    TestConfiguration();
    TestConcurrentProducers();
    TestSendFailure();

    std::printf(
        "Neuspesnih Sender testova: %d\n",
        senderFailures);

    return senderFailures;
}
