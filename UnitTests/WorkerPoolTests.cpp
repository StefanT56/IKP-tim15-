
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cstdint>

#include "WorkerPool.h"
#include "Protocol.h"

static int workerFailed = 0;

static void CheckWorker(
    bool condition,
    const char* description)
{
    std::printf("[%s] %s\n",
        condition ? "PASS" : "FAIL",
        description);

    if (!condition)
        ++workerFailed;
}

struct WorkerTestContext
{
    CRITICAL_SECTION lock;
    HANDLE finishedEvent;

    int expected;
    int completed;

    int seen[3];
    int activePerGroup[3];
    int activeTotal;

    bool sameGroupOverlap;
    bool differentGroupsOverlap;
    bool wrongOrder;
    bool invalidFrame;
};

static int GroupIndex(const char* name)
{
    if (std::strcmp(name, "GrupaA") == 0)
        return 0;

    if (std::strcmp(name, "GrupaB") == 0)
        return 1;

    if (std::strcmp(name, "GrupaC") == 0)
        return 2;

    return -1;
}

static void TestRequestHandler(
    const ServerCore::ScheduledRequest& request,
    void* contextPointer)
{
    WorkerTestContext* context =
        static_cast<WorkerTestContext*>(contextPointer);

    Protocol::Header header{};
    const std::uint8_t* payload = nullptr;
    std::size_t consumed = 0;

    bool frameValid =
        Protocol::ReadFrame(
            request.frame,
            request.frameLength,
            header,
            payload,
            consumed) == Protocol::FrameResult::COMPLETE &&
        consumed == request.frameLength &&
        header.type ==
        Protocol::MessageType::GET_BEST_TERMS;

    int index = GroupIndex(request.groupName);

    EnterCriticalSection(&context->lock);

    if (!frameValid || index < 0)
    {
        context->invalidFrame = true;
    }

    if (index >= 0)
    {
        ++context->seen[index];

        if (!frameValid ||
            header.requestId !=
            static_cast<std::uint32_t>(
                context->seen[index]) ||
            request.connectionId !=
            static_cast<std::uint64_t>(100 + index))
        {
            context->wrongOrder = true;
        }

        ++context->activePerGroup[index];

        if (context->activePerGroup[index] > 1)
            context->sameGroupOverlap = true;
    }

    ++context->activeTotal;

    if (context->activeTotal > 1)
        context->differentGroupsOverlap = true;

    LeaveCriticalSection(&context->lock);

    // Simulira stvarnu obradu zahteva.
    // Daje drugim nitima priliku da rade.
    Sleep(5);

    EnterCriticalSection(&context->lock);

    --context->activeTotal;

    if (index >= 0)
        --context->activePerGroup[index];

    ++context->completed;

    if (context->completed == context->expected)
        SetEvent(context->finishedEvent);

    LeaveCriticalSection(&context->lock);
}

static bool MakeWorkerFrame(
    std::uint32_t requestId,
    std::uint8_t* output,
    std::size_t& length)
{
    return Protocol::BuildFrame(
        Protocol::MessageType::GET_BEST_TERMS,
        requestId,
        nullptr,
        0,
        output,
        32,
        length);
}

static void TestConcurrentProcessing()
{
    using namespace ServerCore;

    WorkerTestContext context{};

    InitializeCriticalSection(&context.lock);

    context.finishedEvent = CreateEventW(
        nullptr, TRUE, FALSE, nullptr);

    context.expected = 120;

    if (context.finishedEvent == nullptr)
    {
        CheckWorker(false,
            "Kreiranje dogadjaja za test");

        DeleteCriticalSection(&context.lock);
        return;
    }

    Scheduler scheduler;

    WorkerPool pool(
        scheduler,
        &TestRequestHandler,
        &context);

    bool started = pool.Start(4);

    CheckWorker(started,
        "Pokretanje 4 stvarne TR niti");

    if (!started)
    {
        CloseHandle(context.finishedEvent);
        DeleteCriticalSection(&context.lock);
        return;
    }

    CheckWorker(
        pool.GetWorkerCount() == 4,
        "Cetiri radne niti aktivne");

    const char* names[3] = {
        "GrupaA", "GrupaB", "GrupaC"
    };

    bool submitted = true;

    // Po 40 zahteva za svaku od 3 grupe.
    for (std::uint32_t i = 1; i <= 40; ++i)
    {
        for (int groupIndex = 0;
            groupIndex < 3;
            ++groupIndex)
        {
            std::uint8_t frame[32] = {};
            std::size_t length = 0;

            if (!MakeWorkerFrame(i, frame, length) ||
                !scheduler.Submit(
                    names[groupIndex],
                    static_cast<std::uint64_t>(
                        100 + groupIndex),
                    frame,
                    length))
            {
                submitted = false;
                break;
            }
        }

        if (!submitted)
            break;
    }

    CheckWorker(submitted,
        "Dodavanje 120 zahteva u 3 grupe");

    CheckWorker(
        scheduler.GetGroupCount() == 3,
        "Tri nezavisna reda grupa");

    bool finished = false;

    if (submitted)
    {
        finished =
            WaitForSingleObject(
                context.finishedEvent,
                15000) == WAIT_OBJECT_0;
    }

    CheckWorker(finished,
        "Svih 120 zahteva obradjeno");

    // Cekamo da radne niti zavrse.
    pool.Stop();

    CheckWorker(
        context.completed == 120 &&
        context.seen[0] == 40 &&
        context.seen[1] == 40 &&
        context.seen[2] == 40,
        "Sve tri grupe obradile po 40 zahteva");

    CheckWorker(
        !context.invalidFrame,
        "Binarne poruke ostaju ispravne");

    CheckWorker(
        !context.wrongOrder,
        "FIFO redosled u svakoj grupi");

    CheckWorker(
        !context.sameGroupOverlap,
        "Ista grupa nikada nema dve aktivne obrade");

    CheckWorker(
        context.differentGroupsOverlap,
        "Razlicite grupe rade paralelno");

    CheckWorker(
        scheduler.GetPendingCount() == 0 &&
        scheduler.GetActiveCount() == 0,
        "Nema preostalih aktivnih zahteva");

    CheckWorker(
        pool.GetWorkerCount() == 0,
        "Sve TR niti su zaustavljene");

    CloseHandle(context.finishedEvent);
    DeleteCriticalSection(&context.lock);
}

static void EmptyHandler(
    const ServerCore::ScheduledRequest&,
    void*)
{
}

static void TestWorkerConfiguration()
{
    using namespace ServerCore;

    Scheduler scheduler;
    WorkerPool pool(scheduler, &EmptyHandler, nullptr);

    CheckWorker(
        !pool.Start(0),
        "Nula radnih niti nije dozvoljeno");

    CheckWorker(
        !pool.Start(33),
        "Preveliki broj niti nije dozvoljen");

    CheckWorker(
        pool.Start(2),
        "Pokretanje dve radne niti");

    CheckWorker(
        !pool.Start(2),
        "Odbijanje dvostrukog pokretanja");

    pool.Stop();

    CheckWorker(
        pool.GetWorkerCount() == 0,
        "Stop oslobadja sve radne niti");

    // Ponovni Stop ne sme izazvati gresku.
    pool.Stop();

    CheckWorker(
        pool.GetWorkerCount() == 0,
        "Ponovljeni Stop je bezbedan");
}

struct ShutdownTestContext
{
    HANDLE enteredEvent;
    volatile LONG finishedCount;
};

static void ShutdownHandler(
    const ServerCore::ScheduledRequest&,
    void* contextPointer)
{
    ShutdownTestContext* context =
        static_cast<ShutdownTestContext*>(contextPointer);

    SetEvent(context->enteredEvent);

    // Simulacija obrade koja je vec zapoceta.
    Sleep(50);

    InterlockedIncrement(&context->finishedCount);
}

static void TestGracefulWorkerStop()
{
    using namespace ServerCore;

    ShutdownTestContext context{};
    context.enteredEvent = CreateEventW(
        nullptr, TRUE, FALSE, nullptr);

    if (context.enteredEvent == nullptr)
    {
        CheckWorker(false,
            "Kreiranje shutdown dogadjaja");
        return;
    }

    Scheduler scheduler;

    WorkerPool pool(
        scheduler,
        &ShutdownHandler,
        &context);

    bool started = pool.Start(2);

    CheckWorker(started,
        "Pokretanje niti za shutdown test");

    if (started)
    {
        std::uint8_t frame[32] = {};
        std::size_t length = 0;

        bool submitted =
            MakeWorkerFrame(1, frame, length) &&
            scheduler.Submit(
                "Gasenje", 500, frame, length);

        CheckWorker(submitted,
            "Predaja zahteva pre gasenja");

        bool entered = submitted &&
            WaitForSingleObject(
                context.enteredEvent,
                3000) == WAIT_OBJECT_0;

        CheckWorker(entered,
            "Radna nit je zapocela obradu");

        // Stop ceka da zapoceta obrada zavrsi.
        pool.Stop();

        CheckWorker(
            !entered ||
            InterlockedCompareExchange(
                &context.finishedCount, 0, 0) == 1,
            "Stop ceka kraj aktivne obrade");

        CheckWorker(
            scheduler.GetActiveCount() == 0,
            "Nema aktivnih zahteva nakon gasenja");
    }

    CloseHandle(context.enteredEvent);
}

int RunWorkerPoolTests()
{
    workerFailed = 0;

    std::printf(
        "\n--- WORKER POOL (TR) TESTOVI ---\n");

    TestConcurrentProcessing();
    TestWorkerConfiguration();
    TestGracefulWorkerStop();

    std::printf(
        "Neuspesnih WorkerPool testova: %d\n",
        workerFailed);

    return workerFailed;
}
