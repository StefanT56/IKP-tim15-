
#include "WorkerPool.h"

#include <process.h>
#include <new>
#include <cstdint>

namespace ServerCore
{
    WorkerPool::WorkerPool(
        Scheduler& schedulerRef,
        RequestHandler requestHandler,
        void* context)
        : scheduler(schedulerRef),
        handler(requestHandler),
        handlerContext(context),
        threads(nullptr),
        threadCount(0)
    {
    }

    WorkerPool::~WorkerPool()
    {
        Stop();
    }

    unsigned __stdcall WorkerPool::ThreadEntry(
        void* argument)
    {
        WorkerPool* pool =
            static_cast<WorkerPool*>(argument);

        if (pool != nullptr)
            pool->RunWorker();

        return 0;
    }

    void WorkerPool::RunWorker()
    {
        while (true)
        {
            ScheduledRequest* request = nullptr;

            // TR ceka dok neka grupa ne postane spremna.
            TakeResult result = scheduler.TakeNext(
                request,
                INFINITE);

            if (result == TakeResult::STOPPED)
                break;

            if (result == TakeResult::FAILED)
                break;

            if (result == TakeResult::TIMEOUT)
                continue;

            if (result != TakeResult::ACQUIRED ||
                request == nullptr)
                continue;

            // Izvrsavanje operacije.
            // Ovde ce se kasnije pozivati OZ.
            handler(*request, handlerContext);

            // Oslobadja grupu za sledeci zahtev
            // i uklanja obradjeni zahtev iz memorije.
            if (!scheduler.Complete(request))
                break;
        }
    }

    bool WorkerPool::Start(std::size_t workerCount)
    {
        if (threads != nullptr ||
            handler == nullptr ||
            !scheduler.IsValid() ||
            workerCount == 0 ||
            workerCount > MAX_WORKERS)
        {
            return false;
        }

        HANDLE* newThreads =
            new (std::nothrow) HANDLE[workerCount]{};

        if (newThreads == nullptr)
            return false;

        threads = newThreads;
        threadCount = 0;

        for (std::size_t i = 0;
            i < workerCount;
            ++i)
        {
            uintptr_t threadHandle = _beginthreadex(
                nullptr,
                0,
                &WorkerPool::ThreadEntry,
                this,
                0,
                nullptr);

            if (threadHandle == 0)
            {
                // Zaustavljanje vec kreiranih niti.
                scheduler.Stop(threadCount);

                for (std::size_t j = 0;
                    j < threadCount;
                    ++j)
                {
                    WaitForSingleObject(
                        threads[j],
                        INFINITE);

                    CloseHandle(threads[j]);
                }

                delete[] threads;

                threads = nullptr;
                threadCount = 0;

                return false;
            }

            threads[i] =
                reinterpret_cast<HANDLE>(threadHandle);

            ++threadCount;
        }

        return true;
    }

    void WorkerPool::Stop()
    {
        if (threads == nullptr)
            return;

        // Budi niti koje cekaju u TakeNext().
        scheduler.Stop(threadCount);

        // Sacekaj da svaka nit zavrsi
        // trenutno aktivnu obradu.
        for (std::size_t i = 0;
            i < threadCount;
            ++i)
        {
            if (threads[i] != nullptr)
            {
                WaitForSingleObject(
                    threads[i],
                    INFINITE);

                CloseHandle(threads[i]);
                threads[i] = nullptr;
            }
        }

        delete[] threads;

        threads = nullptr;
        threadCount = 0;
    }

    std::size_t WorkerPool::GetWorkerCount() const
    {
        return threadCount;
    }
}
