
#include "Sender.h"

#include <process.h>
#include <cstring>
#include <new>

namespace ServerCore
{
    Sender::Sender(
        SendFrameCallback sendCallback,
        void* context)
        : availableSemaphore(nullptr),
        senderThread(nullptr),
        started(false),
        stopping(false),
        callback(sendCallback),
        callbackContext(context),
        pendingCount(0),
        sentCount(0),
        failedCount(0)
    {
        InitializeCriticalSection(&lock);

        availableSemaphore = CreateSemaphoreW(
            nullptr,
            0,
            0x7fffffff,
            nullptr);
    }

    Sender::~Sender()
    {
        Stop();

        // Zastitno ciscenje u slucaju
        // neuspeha cekanja na semafor.
        EnterCriticalSection(&lock);

        void* raw = nullptr;

        while (pendingFrames.Dequeue(raw))
        {
            OutboundFrame* item =
                static_cast<OutboundFrame*>(raw);

            delete item;
        }

        pendingCount = 0;

        LeaveCriticalSection(&lock);

        if (availableSemaphore != nullptr)
        {
            CloseHandle(availableSemaphore);
            availableSemaphore = nullptr;
        }

        DeleteCriticalSection(&lock);
    }

    bool Sender::IsValid() const
    {
        return availableSemaphore != nullptr &&
            callback != nullptr;
    }

    unsigned __stdcall Sender::ThreadEntry(
        void* argument)
    {
        Sender* sender =
            static_cast<Sender*>(argument);

        if (sender != nullptr)
            sender->Run();

        return 0;
    }

    bool Sender::Start()
    {
        EnterCriticalSection(&lock);

        if (!IsValid() || started || stopping)
        {
            LeaveCriticalSection(&lock);
            return false;
        }

        uintptr_t handle = _beginthreadex(
            nullptr,
            0,
            &Sender::ThreadEntry,
            this,
            0,
            nullptr);

        if (handle == 0)
        {
            LeaveCriticalSection(&lock);
            return false;
        }

        senderThread =
            reinterpret_cast<HANDLE>(handle);

        started = true;

        LeaveCriticalSection(&lock);

        return true;
    }

    bool Sender::Enqueue(
        std::uint64_t connectionId,
        const std::uint8_t* frame,
        std::size_t frameLength)
    {
        if (connectionId == 0 ||
            frame == nullptr ||
            frameLength < Protocol::HEADER_SIZE ||
            frameLength > Protocol::MAX_MESSAGE_SIZE)
        {
            return false;
        }

        // U TS red ulaze samo kompletni
        // i strukturno ispravni okviri.
        Protocol::Header header{};
        const std::uint8_t* payload = nullptr;
        std::size_t consumed = 0;

        if (Protocol::ReadFrame(
            frame,
            frameLength,
            header,
            payload,
            consumed)
            != Protocol::FrameResult::COMPLETE ||
            consumed != frameLength)
        {
            return false;
        }

        OutboundFrame* item =
            new (std::nothrow) OutboundFrame{};

        if (item == nullptr)
            return false;

        item->connectionId = connectionId;
        item->frameLength = frameLength;

        std::memcpy(
            item->frame,
            frame,
            frameLength);

        EnterCriticalSection(&lock);

        if (!started || stopping)
        {
            LeaveCriticalSection(&lock);
            delete item;
            return false;
        }

        if (!pendingFrames.Enqueue(item))
        {
            LeaveCriticalSection(&lock);
            delete item;
            return false;
        }

        ++pendingCount;

        // Budi jedinu TS nit.
        // Poziv je pod istom bravom kao Enqueue
        // kako stanje reda i semafora ne bi
        // moglo da se razidje sa Stop().
        LONG previousCount = 0;

        bool signaled = ReleaseSemaphore(
            availableSemaphore,
            1,
            &previousCount) != 0;

        LeaveCriticalSection(&lock);

        // Na uobicajenom putu ovaj poziv uspeva.
        // Ako ne uspe, TS moze preuzeti zahtev
        // tek ako postoji drugi signal.
        return signaled;
    }

    void Sender::Run()
    {
        while (true)
        {
            DWORD result = WaitForSingleObject(
                availableSemaphore,
                INFINITE);

            if (result != WAIT_OBJECT_0)
                break;

            OutboundFrame* item = nullptr;
            bool shouldStop = false;

            EnterCriticalSection(&lock);

            void* raw = nullptr;

            if (pendingFrames.Dequeue(raw))
            {
                item =
                    static_cast<OutboundFrame*>(raw);

                if (pendingCount > 0)
                    --pendingCount;
            }
            else if (stopping)
            {
                shouldStop = true;
            }

            LeaveCriticalSection(&lock);

            if (shouldStop)
                break;

            if (item == nullptr)
                continue;

            // Jedino ova nit poziva callback.
            // Nema ispreplitanja send operacija
            // iz vise radnih niti.
            bool success = callback(
                item->connectionId,
                item->frame,
                item->frameLength,
                callbackContext);

            delete item;

            EnterCriticalSection(&lock);

            if (success)
                ++sentCount;
            else
                ++failedCount;

            LeaveCriticalSection(&lock);
        }
    }

    void Sender::Stop()
    {
        HANDLE threadToWait = nullptr;

        EnterCriticalSection(&lock);

        if (!started || senderThread == nullptr)
        {
            LeaveCriticalSection(&lock);
            return;
        }

        stopping = true;

        threadToWait = senderThread;

        // Budi nit ako je trenutno red prazan.
        ReleaseSemaphore(
            availableSemaphore,
            1,
            nullptr);

        LeaveCriticalSection(&lock);

        // Pozivati sa upravljacke niti,
        // nikada iz samog TS callback-a.
        WaitForSingleObject(
            threadToWait,
            INFINITE);

        EnterCriticalSection(&lock);

        CloseHandle(senderThread);
        senderThread = nullptr;

        LeaveCriticalSection(&lock);
    }

    std::size_t Sender::GetPendingCount() const
    {
        EnterCriticalSection(&lock);
        std::size_t value = pendingCount;
        LeaveCriticalSection(&lock);

        return value;
    }

    std::size_t Sender::GetSentCount() const
    {
        EnterCriticalSection(&lock);
        std::size_t value = sentCount;
        LeaveCriticalSection(&lock);

        return value;
    }

    std::size_t Sender::GetFailedCount() const
    {
        EnterCriticalSection(&lock);
        std::size_t value = failedCount;
        LeaveCriticalSection(&lock);

        return value;
    }
}
