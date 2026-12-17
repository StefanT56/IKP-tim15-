
#include "Scheduler.h"

#include <cstring>
#include <new>
#include <climits>

namespace ServerCore
{
    bool Scheduler::ValidName(const char* name)
    {
        if (name == nullptr)
            return false;

        std::size_t length = 0;

        while (length <= 64 && name[length] != '\0')
            ++length;

        return length >= 1 && length <= 64;
    }

    Scheduler::Scheduler()
        : groupIndex(257),
        allGroups(nullptr),
        readyHead(nullptr),
        readyTail(nullptr),
        groupCount(0),
        pendingCount(0),
        activeCount(0),
        readySemaphore(nullptr),
        stopping(false)
    {
        InitializeCriticalSection(&lock);

        // S-Z: broj grupa spremnih za obradu.
        readySemaphore = CreateSemaphoreW(
            nullptr,
            0,
            LONG_MAX,
            nullptr);
    }

    Scheduler::~Scheduler()
    {
        // Destruktor se poziva tek kada server
        // zaustavi i saceka sve radne niti.
        Stop(0);

        EnterCriticalSection(&lock);

        GroupState* group = allGroups;

        while (group != nullptr)
        {
            GroupState* next = group->nextAll;

            // U normalnom gasenju nema aktivnih niti.
            delete group->activeRequest;

            void* item = nullptr;

            while (group->requests.Dequeue(item))
            {
                delete static_cast<ScheduledRequest*>(item);
            }

            delete group;
            group = next;
        }

        allGroups = nullptr;
        readyHead = nullptr;
        readyTail = nullptr;

        groupCount = 0;
        pendingCount = 0;
        activeCount = 0;

        LeaveCriticalSection(&lock);

        if (readySemaphore != nullptr)
        {
            CloseHandle(readySemaphore);
            readySemaphore = nullptr;
        }

        DeleteCriticalSection(&lock);

        // HashMap ce u svom destruktoru osloboditi
        // sopstvene cvorove i kopije kljuceva.
    }

    bool Scheduler::IsValid() const
    {
        return readySemaphore != nullptr &&
            groupIndex.IsValid();
    }

    // Dodavanje grupe na kraj reda spremnih grupa.
    void Scheduler::MarkReady(GroupState* group)
    {
        if (group == nullptr ||
            group->busy ||
            group->ready ||
            group->requests.IsEmpty())
        {
            return;
        }

        group->ready = true;
        group->nextReady = nullptr;

        if (readyTail == nullptr)
        {
            readyHead = group;
            readyTail = group;
        }
        else
        {
            readyTail->nextReady = group;
            readyTail = group;
        }

        // Jedan signal za jednu spremnu grupu.
        ReleaseSemaphore(
            readySemaphore,
            1,
            nullptr);
    }

    bool Scheduler::Submit(
        const char* groupName,
        std::uint64_t connectionId,
        const std::uint8_t* frame,
        std::size_t frameLength)
    {
        if (!IsValid() ||
            !ValidName(groupName) ||
            connectionId == 0 ||
            frame == nullptr ||
            frameLength < 12 ||
            frameLength > MAX_FRAME_SIZE)
        {
            return false;
        }

        // Kopija je neophodna jer ce TP
        // kasnije koristiti svoj prijemni bafer.
        ScheduledRequest* request =
            new (std::nothrow) ScheduledRequest{};

        if (request == nullptr)
            return false;

        std::memcpy(
            request->groupName,
            groupName,
            std::strlen(groupName) + 1);

        request->connectionId = connectionId;
        request->frameLength = frameLength;

        std::memcpy(
            request->frame,
            frame,
            frameLength);

        EnterCriticalSection(&lock);

        if (stopping)
        {
            LeaveCriticalSection(&lock);
            delete request;
            return false;
        }

        GroupState* group = static_cast<GroupState*>(
            groupIndex.Find(groupName));

        if (group == nullptr)
        {
            group = new (std::nothrow) GroupState{};

            if (group == nullptr)
            {
                LeaveCriticalSection(&lock);
                delete request;
                return false;
            }

            std::memcpy(
                group->name,
                groupName,
                std::strlen(groupName) + 1);

            group->busy = false;
            group->ready = false;
            group->activeRequest = nullptr;
            group->nextReady = nullptr;
            group->nextAll = nullptr;

            if (!group->requests.Enqueue(request))
            {
                delete group;
                LeaveCriticalSection(&lock);
                delete request;
                return false;
            }

            if (!groupIndex.Insert(groupName, group))
            {
                delete group;
                LeaveCriticalSection(&lock);
                delete request;
                return false;
            }

            group->nextAll = allGroups;
            allGroups = group;
            ++groupCount;
        }
        else
        {
            if (!group->requests.Enqueue(request))
            {
                LeaveCriticalSection(&lock);
                delete request;
                return false;
            }
        }

        ++pendingCount;

        // Ako grupa nije trenutno zauzeta,
        // postaje spremna za jednu TR nit.
        MarkReady(group);

        LeaveCriticalSection(&lock);

        return true;
    }

    TakeResult Scheduler::TakeNext(
        ScheduledRequest*& request,
        DWORD timeoutMs)
    {
        request = nullptr;

        if (!IsValid())
            return TakeResult::FAILED;

        DWORD waitResult = WaitForSingleObject(
            readySemaphore,
            timeoutMs);

        if (waitResult == WAIT_TIMEOUT)
            return TakeResult::TIMEOUT;

        if (waitResult != WAIT_OBJECT_0)
            return TakeResult::FAILED;

        EnterCriticalSection(&lock);

        if (stopping)
        {
            LeaveCriticalSection(&lock);
            return TakeResult::STOPPED;
        }

        GroupState* group = readyHead;

        if (group == nullptr)
        {
            LeaveCriticalSection(&lock);
            return TakeResult::FAILED;
        }

        // Uklanjanje prve spremne grupe.
        readyHead = group->nextReady;

        if (readyHead == nullptr)
            readyTail = nullptr;

        group->nextReady = nullptr;
        group->ready = false;

        void* item = nullptr;

        if (!group->requests.Dequeue(item) ||
            item == nullptr)
        {
            LeaveCriticalSection(&lock);
            return TakeResult::FAILED;
        }

        // Od sada je grupa rezervisana
        // za jednu jedinu radnu nit.
        group->busy = true;

        request = static_cast<ScheduledRequest*>(item);
        group->activeRequest = request;

        --pendingCount;
        ++activeCount;

        LeaveCriticalSection(&lock);

        return TakeResult::ACQUIRED;
    }

    bool Scheduler::Complete(ScheduledRequest* request)
    {
        if (request == nullptr)
            return false;

        EnterCriticalSection(&lock);

        GroupState* group = static_cast<GroupState*>(
            groupIndex.Find(request->groupName));

        if (group == nullptr ||
            !group->busy ||
            group->activeRequest != request)
        {
            LeaveCriticalSection(&lock);
            return false;
        }

        group->activeRequest = nullptr;
        group->busy = false;

        --activeCount;

        // Ako postoje dodatni zahtevi iste grupe,
        // ona se vraca NA KRAJ reda spremnih grupa.
        // Tako dobijamo round-robin raspored.
        if (!stopping)
            MarkReady(group);

        LeaveCriticalSection(&lock);

        // Scheduler oslobadja obradjeni zahtev.
        delete request;

        return true;
    }

    void Scheduler::Stop(std::size_t workerCount)
    {
        if (readySemaphore == nullptr)
            return;

        EnterCriticalSection(&lock);

        if (!stopping)
        {
            stopping = true;

            // Budimo TR niti koje cekaju posao.
            // Stvarni server prvo zaustavlja TP,
            // zatim TO/TR i ceka izlazak svih niti.
            for (std::size_t i = 0;
                i < workerCount && i < LONG_MAX;
                ++i)
            {
                ReleaseSemaphore(
                    readySemaphore,
                    1,
                    nullptr);
            }
        }

        LeaveCriticalSection(&lock);
    }

    std::size_t Scheduler::GetGroupCount() const
    {
        EnterCriticalSection(&lock);
        std::size_t count = groupCount;
        LeaveCriticalSection(&lock);

        return count;
    }

    std::size_t Scheduler::GetPendingCount() const
    {
        EnterCriticalSection(&lock);
        std::size_t count = pendingCount;
        LeaveCriticalSection(&lock);

        return count;
    }

    std::size_t Scheduler::GetActiveCount() const
    {
        EnterCriticalSection(&lock);
        std::size_t count = activeCount;
        LeaveCriticalSection(&lock);

        return count;
    }
}
