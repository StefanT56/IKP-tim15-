
#include <cstdio>
#include <cstring>
#include <cstdint>

#include "Scheduler.h"
#include "Protocol.h"

static int schedulerFailed = 0;

static void CheckScheduler(
    bool condition,
    const char* description)
{
    std::printf(
        "[%s] %s\n",
        condition ? "PASS" : "FAIL",
        description);

    if (!condition)
        ++schedulerFailed;
}

static bool CreateTestFrame(
    std::uint32_t requestId,
    std::uint8_t* frame,
    std::size_t capacity,
    std::size_t& length)
{
    return Protocol::BuildFrame(
        Protocol::MessageType::GET_BEST_TERMS,
        requestId,
        nullptr,
        0,
        frame,
        capacity,
        length);
}

static bool CheckRequestId(
    const ServerCore::ScheduledRequest* request,
    std::uint32_t expectedId)
{
    if (request == nullptr)
        return false;

    Protocol::Header header{};
    const std::uint8_t* payload = nullptr;
    std::size_t consumed = 0;

    return Protocol::ReadFrame(
        request->frame,
        request->frameLength,
        header,
        payload,
        consumed) == Protocol::FrameResult::COMPLETE &&
        header.requestId == expectedId &&
        consumed == request->frameLength;
}

static void TestGroupScheduling()
{
    using namespace ServerCore;

    Scheduler scheduler;

    CheckScheduler(
        scheduler.IsValid(),
        "Rasporedjivac uspesno kreiran");

    CheckScheduler(
        scheduler.GetGroupCount() == 0 &&
        scheduler.GetPendingCount() == 0,
        "Pocetno nema grupa ni zahteva");

    ScheduledRequest* none = nullptr;

    CheckScheduler(
        scheduler.TakeNext(none, 0) ==
        TakeResult::TIMEOUT &&
        none == nullptr,
        "Prazan red ne vraca zahtev");

    std::uint8_t frame1[32] = {};
    std::uint8_t frame2[32] = {};
    std::uint8_t frame3[32] = {};

    std::size_t size1 = 0;
    std::size_t size2 = 0;
    std::size_t size3 = 0;

    bool prepared =
        CreateTestFrame(1, frame1,
            sizeof(frame1), size1) &&
        CreateTestFrame(2, frame2,
            sizeof(frame2), size2) &&
        CreateTestFrame(3, frame3,
            sizeof(frame3), size3);

    CheckScheduler(
        prepared,
        "Pripremljena tri binarna zahteva");

    if (!prepared)
        return;

    CheckScheduler(
        scheduler.Submit("GrupaA", 100,
            frame1, size1) &&
        scheduler.Submit("GrupaA", 100,
            frame2, size2) &&
        scheduler.Submit("GrupaB", 200,
            frame3, size3),
        "Dodavanje zahteva u dve grupe");

    CheckScheduler(
        scheduler.GetGroupCount() == 2 &&
        scheduler.GetPendingCount() == 3,
        "Dve grupe i tri zahteva");

    // Originalni bafer TP-a moze da se promeni.
    frame1[11] = 99;

    ScheduledRequest* a1 = nullptr;
    ScheduledRequest* b1 = nullptr;
    ScheduledRequest* a2 = nullptr;

    CheckScheduler(
        scheduler.TakeNext(a1, 0) ==
        TakeResult::ACQUIRED &&
        CheckRequestId(a1, 1) &&
        std::strcmp(
            a1->groupName, "GrupaA") == 0,
        "Prvi zahtev iz grupe A");

    CheckScheduler(
        a1 != nullptr &&
        a1->connectionId == 100,
        "Zahtev cuva identitet konekcije");

    CheckScheduler(
        CheckRequestId(a1, 1),
        "Scheduler cuva sopstvenu kopiju poruke");

    CheckScheduler(
        scheduler.TakeNext(b1, 0) ==
        TakeResult::ACQUIRED &&
        CheckRequestId(b1, 3) &&
        std::strcmp(
            b1->groupName, "GrupaB") == 0,
        "Druga grupa moze paralelno da radi");

    CheckScheduler(
        scheduler.GetActiveCount() == 2 &&
        scheduler.GetPendingCount() == 1,
        "Dve aktivne grupe i jedan zahtev na cekanju");

    ScheduledRequest* blocked = nullptr;

    CheckScheduler(
        scheduler.TakeNext(blocked, 0) ==
        TakeResult::TIMEOUT &&
        blocked == nullptr,
        "Drugi zahtev grupe A ne moze paralelno");

    CheckScheduler(
        scheduler.Complete(b1),
        "Zavrsena obrada grupe B");

    b1 = nullptr;

    CheckScheduler(
        scheduler.TakeNext(blocked, 0) ==
        TakeResult::TIMEOUT,
        "Grupa A ostaje zauzeta");

    CheckScheduler(
        scheduler.Complete(a1),
        "Zavrsena prva obrada grupe A");

    a1 = nullptr;

    CheckScheduler(
        scheduler.TakeNext(a2, 0) ==
        TakeResult::ACQUIRED &&
        CheckRequestId(a2, 2),
        "Sledeci zahtev iste grupe obradjuje se redom");

    CheckScheduler(
        scheduler.Complete(a2),
        "Zavrsena druga obrada grupe A");

    a2 = nullptr;

    CheckScheduler(
        scheduler.GetPendingCount() == 0 &&
        scheduler.GetActiveCount() == 0,
        "Svi zahtevi obradjeni");

    // Nevalidni zahtevi se odbijaju.
    char longName[66];

    std::memset(longName, 'X', 65);
    longName[65] = '\0';

    CheckScheduler(
        !scheduler.Submit(
            "", 1, frame2, size2) &&
        !scheduler.Submit(
            longName, 1, frame2, size2) &&
        !scheduler.Submit(
            nullptr, 1, frame2, size2),
        "Odbijanje nevalidnih imena grupa");

    CheckScheduler(
        !scheduler.Submit(
            "GrupaA", 0, frame2, size2) &&
        !scheduler.Submit(
            "GrupaA", 1, nullptr, size2) &&
        !scheduler.Submit(
            "GrupaA", 1, frame2, 0),
        "Odbijanje nevalidnih podataka zahteva");

    CheckScheduler(
        scheduler.GetPendingCount() == 0,
        "Nevalidni zahtevi ne menjaju red");
}

static void TestLargeQueue()
{
    using namespace ServerCore;

    Scheduler scheduler;

    std::uint8_t frame[32] = {};
    std::size_t frameSize = 0;

    bool allSubmitted = true;

    // Hiljadu zahteva iste grupe.
    for (std::uint32_t i = 1; i <= 1000; ++i)
    {
        if (!CreateTestFrame(
            i, frame, sizeof(frame), frameSize) ||
            !scheduler.Submit(
                "VelikaGrupa", 100,
                frame, frameSize))
        {
            allSubmitted = false;
            break;
        }
    }

    CheckScheduler(
        allSubmitted,
        "Dodavanje 1000 zahteva u FIFO red");

    CheckScheduler(
        allSubmitted &&
        scheduler.GetPendingCount() == 1000 &&
        scheduler.GetGroupCount() == 1,
        "Jedna grupa sa 1000 zahteva");

    bool orderCorrect = allSubmitted;

    if (allSubmitted)
    {
        for (std::uint32_t i = 1; i <= 1000; ++i)
        {
            ScheduledRequest* request = nullptr;

            if (scheduler.TakeNext(
                request, 0) != TakeResult::ACQUIRED)
            {
                orderCorrect = false;
                break;
            }

            if (!CheckRequestId(request, i))
                orderCorrect = false;

            if (!scheduler.Complete(request))
            {
                orderCorrect = false;
                break;
            }
        }
    }

    CheckScheduler(
        orderCorrect,
        "FIFO redosled svih 1000 zahteva");

    CheckScheduler(
        scheduler.GetPendingCount() == 0 &&
        scheduler.GetActiveCount() == 0,
        "Red prazan posle 1000 obrada");
}

static void TestShutdown()
{
    using namespace ServerCore;

    Scheduler scheduler;

    std::uint8_t frame[32] = {};
    std::size_t frameSize = 0;

    bool ready = CreateTestFrame(
        55, frame, sizeof(frame), frameSize);

    CheckScheduler(
        ready && scheduler.Submit(
            "Gasenje", 300, frame, frameSize),
        "Zahtev pre gasenja prihvacen");

    // Jedna potencijalno uspavana radna nit.
    scheduler.Stop(1);

    ScheduledRequest* request = nullptr;

    CheckScheduler(
        scheduler.TakeNext(request, 0) ==
        TakeResult::STOPPED,
        "Zaustavljen scheduler ne izdaje nove zahteve");

    CheckScheduler(
        !scheduler.Submit(
            "Gasenje", 300, frame, frameSize),
        "Novi zahtevi se odbijaju nakon gasenja");
}

int RunSchedulerTests()
{
    schedulerFailed = 0;

    std::printf(
        "\n--- SCHEDULER (TO) TESTOVI ---\n");

    TestGroupScheduling();
    TestLargeQueue();
    TestShutdown();

    std::printf(
        "Neuspesnih Scheduler testova: %d\n",
        schedulerFailed);

    return schedulerFailed;
}

