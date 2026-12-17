
#pragma once

#include <windows.h>
#include <cstddef>
#include <cstdint>

#include "Queue.h"
#include "HashMap.h"

namespace ServerCore
{
    constexpr std::size_t MAX_FRAME_SIZE = 4096;

    // Zahtev spreman za obradu radne niti.
    // Cuvamo kopiju cele TCP poruke.
    struct ScheduledRequest
    {
        char groupName[65];

        // Jedinstveni ID konekcije dodeljuje server.
        std::uint64_t connectionId;

        std::size_t frameLength;
        std::uint8_t frame[MAX_FRAME_SIZE];
    };

    enum class TakeResult
    {
        ACQUIRED,
        TIMEOUT,
        STOPPED,
        FAILED
    };

    class Scheduler
    {
    private:
        struct GroupState
        {
            char name[65];

            // Nas rucno implementirani FIFO red.
            Queue requests;

            bool busy;
            bool ready;

            ScheduledRequest* activeRequest;

            GroupState* nextReady;
            GroupState* nextAll;
        };

        HashMap groupIndex;

        GroupState* allGroups;
        GroupState* readyHead;
        GroupState* readyTail;

        std::size_t groupCount;
        std::size_t pendingCount;
        std::size_t activeCount;

        mutable CRITICAL_SECTION lock;
        HANDLE readySemaphore;

        bool stopping;

        static bool ValidName(const char* name);

        // Poziva se dok je lock zauzet.
        void MarkReady(GroupState* group);

    public:
        Scheduler();
        ~Scheduler();

        Scheduler(const Scheduler&) = delete;
        Scheduler& operator=(const Scheduler&) = delete;

        bool IsValid() const;

        // TP predaje kopiju kompletne poruke.
        bool Submit(
            const char* groupName,
            std::uint64_t connectionId,
            const std::uint8_t* frame,
            std::size_t frameLength);

        // TR preuzima jedan zahtev.
        // timeoutMs = 0 znaci bez cekanja.
        TakeResult TakeNext(
            ScheduledRequest*& request,
            DWORD timeoutMs);

        // TR zavrsava obradu i oslobadja grupu.
        bool Complete(ScheduledRequest* request);

        // Zaustavlja prihvatanje novih zadataka.
        // Broj niti koje treba probuditi daje server.
        void Stop(std::size_t workerCount);

        std::size_t GetGroupCount() const;
        std::size_t GetPendingCount() const;
        std::size_t GetActiveCount() const;
    };
}

