
#pragma once

#include <windows.h>
#include <cstddef>
#include <cstdint>

#include "GroupRegistry.h"
#include "OperationCodec.h"
#include "Protocol.h"

namespace ServerCore
{
    // Serverski kontekst jedne TCP konekcije.
    // Klijent ne moze sam da postavlja ova polja.
    class ConnectionSession
    {
        friend class OperationProcessor;

    private:
        mutable CRITICAL_SECTION lock;

        std::uint64_t connectionId;
        std::uintptr_t socketHandle;

        bool connected;

        char groupName[65];
        char processName[65];

    public:
        ConnectionSession(
            std::uint64_t connectionId,
            std::uintptr_t socketHandle);

        ~ConnectionSession();

        ConnectionSession(
            const ConnectionSession&) = delete;

        ConnectionSession& operator=(
            const ConnectionSession&) = delete;

        bool IsConnected() const;
        std::uint64_t GetConnectionId() const;
    };

    // Rezultat jednog izvrsenog zahteva.
    // TS ce kasnije preuzimati gotove okvire.
    struct OperationOutcome
    {
        Protocol::Status status;

        std::uint8_t responseFrame[
            Protocol::MAX_MESSAGE_SIZE];

        std::size_t responseLength;

        // Samo za pozitivnu promenu konsenzusa.
        bool hasNotification;

        char notificationGroup[65];

        std::uint8_t notificationFrame[
            Protocol::MAX_MESSAGE_SIZE];

        std::size_t notificationLength;

        // Za uklanjanje clanstva obrisane sesije.
        // TCP soket se NE zatvara automatski.
        bool deletedWasConnected;
        std::uint64_t deletedSessionId;
        std::uintptr_t deletedSocketHandle;
    };

    class OperationProcessor
    {
    private:
        GroupRegistry registry;

        // Stiti pristup HashMap registru.
        mutable CRITICAL_SECTION registryLock;

        Group* FindGroup(
            const char* groupName);

        static Protocol::Status MapRegistryResult(
            RegistryResult result);

        static Protocol::Status MapDeleteResult(
            DeleteResult result);

        static bool ValidSessionMember(
            const ConnectionSession& session,
            const Group* group);

        static bool BuildNotification(
            const Group* group,
            bool changed,
            OperationOutcome& outcome);

    public:
        explicit OperationProcessor(
            std::size_t configuredTermCount);

        ~OperationProcessor();

        OperationProcessor(
            const OperationProcessor&) = delete;

        OperationProcessor& operator=(
            const OperationProcessor&) = delete;

        bool IsValid() const;

        // Obradjuje jedan kompletan binarni zahtev.
        // Rezultat sadrzi gotov RESPONSE.
        //
        // Poziv za istu grupu mora proci kroz
        // TO rasporedjivac.
        bool ProcessFrame(
            ConnectionSession& session,
            const std::uint8_t* frame,
            std::size_t frameLength,
            OperationOutcome& outcome);

        // Koristi se pri prekidu veze.
        // Pozivati serijalizovano sa ostalim
        // operacijama iste grupe.
        bool Disconnect(
            ConnectionSession& session);

        std::size_t GetGroupCount() const;
    };
}
