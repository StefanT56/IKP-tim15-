
#pragma once

#include <windows.h>
#include <cstddef>

#include "Scheduler.h"

namespace ServerCore
{
    // Funkcija koju TR poziva za svaki preuzeti zahtev.
    // Zahtev ostaje validan samo tokom ovog poziva.
    using RequestHandler = void (*)(
        const ScheduledRequest& request,
        void* context);

    class WorkerPool
    {
    private:
        static constexpr std::size_t MAX_WORKERS = 32;

        Scheduler& scheduler;

        RequestHandler handler;
        void* handlerContext;

        HANDLE* threads;
        std::size_t threadCount;

        // Ulazna funkcija svake TR niti.
        static unsigned __stdcall ThreadEntry(
            void* argument);

        void RunWorker();

    public:
        WorkerPool(
            Scheduler& scheduler,
            RequestHandler handler,
            void* context);

        ~WorkerPool();

        WorkerPool(const WorkerPool&) = delete;
        WorkerPool& operator=(const WorkerPool&) = delete;

        // Pokrece zadati broj radnih niti.
        bool Start(std::size_t workerCount);

        // Zaustavlja rasporedjivac i ceka niti.
        void Stop();

        std::size_t GetWorkerCount() const;
    };
}
