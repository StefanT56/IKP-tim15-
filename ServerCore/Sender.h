
#pragma once

#include <windows.h>
#include <cstddef>
#include <cstdint>

#include "Queue.h"
#include "Protocol.h"

namespace ServerCore
{
    // Poziva je iskljucivo TS nit.
    //
    // connectionId se koristi za pronalazenje
    // aktivne TCP konekcije u mreznom sloju.
    using SendFrameCallback = bool (*)(
        std::uint64_t connectionId,
        const std::uint8_t* frame,
        std::size_t frameLength,
        void* context);

    struct OutboundFrame
    {
        std::uint64_t connectionId;
        std::size_t frameLength;

        std::uint8_t frame[
            Protocol::MAX_MESSAGE_SIZE];
    };

    class Sender
    {
    private:
        Queue pendingFrames;

        mutable CRITICAL_SECTION lock;

        HANDLE availableSemaphore;
        HANDLE senderThread;

        bool started;
        bool stopping;

        SendFrameCallback callback;
        void* callbackContext;

        std::size_t pendingCount;
        std::size_t sentCount;
        std::size_t failedCount;

        static unsigned __stdcall ThreadEntry(
            void* argument);

        void Run();

    public:
        Sender(
            SendFrameCallback callback,
            void* context);

        ~Sender();

        Sender(const Sender&) = delete;
        Sender& operator=(const Sender&) = delete;

        bool IsValid() const;

        // Pokrece jednu TS nit.
        // Sender se pokrece jednom tokom
        // svog zivotnog ciklusa.
        bool Start();

        // Kopira kompletan binarni okvir u red.
        bool Enqueue(
            std::uint64_t connectionId,
            const std::uint8_t* frame,
            std::size_t frameLength);

        // Odbija nove poruke i ceka da se
        // postojece poruke obrade.
        void Stop();

        std::size_t GetPendingCount() const;
        std::size_t GetSentCount() const;
        std::size_t GetFailedCount() const;
    };
}
