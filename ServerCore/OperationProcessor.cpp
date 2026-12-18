
#include "OperationProcessor.h"

#include <cstring>
#include <limits>

namespace ServerCore
{
    // ========================================
    // CONNECTION SESSION
    // ========================================

    ConnectionSession::ConnectionSession(
        std::uint64_t id,
        std::uintptr_t handle)
        : connectionId(id),
        socketHandle(handle),
        connected(false),
        groupName{},
        processName{}
    {
        InitializeCriticalSection(&lock);
    }

    ConnectionSession::~ConnectionSession()
    {
        DeleteCriticalSection(&lock);
    }

    bool ConnectionSession::IsConnected() const
    {
        EnterCriticalSection(&lock);

        bool result = connected;

        LeaveCriticalSection(&lock);

        return result;
    }

    std::uint64_t ConnectionSession::GetConnectionId() const
    {
        return connectionId;
    }

    // ========================================
    // OPERATION PROCESSOR
    // ========================================

    OperationProcessor::OperationProcessor(
        std::size_t configuredTermCount)
        : registry(configuredTermCount)
    {
        InitializeCriticalSection(&registryLock);
    }

    OperationProcessor::~OperationProcessor()
    {
        DeleteCriticalSection(&registryLock);
    }

    bool OperationProcessor::IsValid() const
    {
        return registry.IsValid();
    }

    std::size_t OperationProcessor::GetGroupCount() const
    {
        EnterCriticalSection(&registryLock);

        std::size_t count = registry.GetGroupCount();

        LeaveCriticalSection(&registryLock);

        return count;
    }

    // Pronalazenje grupe kroz registar.
    Group* OperationProcessor::FindGroup(
        const char* groupName)
    {
        EnterCriticalSection(&registryLock);

        Group* group =
            registry.FindGroupForProcessing(groupName);

        LeaveCriticalSection(&registryLock);

        // Grupe ostaju u registru dok OZ postoji.
        return group;
    }

    // ========================================
    // MAPIRANJE STATUSA
    // ========================================

    Protocol::Status OperationProcessor::MapRegistryResult(
        RegistryResult result)
    {
        switch (result)
        {
        case RegistryResult::OK:
            return Protocol::Status::OK;

        case RegistryResult::INVALID_REQUEST:
            return Protocol::Status::INVALID_REQUEST;

        case RegistryResult::NOT_IN_GROUP:
            return Protocol::Status::NOT_IN_GROUP;

        case RegistryResult::NOT_FOUND:
            return Protocol::Status::NOT_FOUND;

        case RegistryResult::ALREADY_EXISTS:
            return Protocol::Status::ALREADY_EXISTS;

        default:
            return Protocol::Status::INTERNAL_ERROR;
        }
    }

    Protocol::Status OperationProcessor::MapDeleteResult(
        DeleteResult result)
    {
        switch (result)
        {
        case DeleteResult::OK:
            return Protocol::Status::OK;

        case DeleteResult::INVALID_REQUEST:
            return Protocol::Status::INVALID_REQUEST;

        case DeleteResult::NOT_IN_GROUP:
            return Protocol::Status::NOT_IN_GROUP;

        case DeleteResult::NOT_FOUND:
            return Protocol::Status::NOT_FOUND;

        default:
            return Protocol::Status::INTERNAL_ERROR;
        }
    }

    // ========================================
    // PROVERA SESIJE
    // ========================================

    bool OperationProcessor::ValidSessionMember(
        const ConnectionSession& session,
        const Group* group)
    {
        if (!session.connected ||
            group == nullptr)
        {
            return false;
        }

        const Member* member =
            group->FindMember(session.processName);

        return member != nullptr &&
            member->status == MemberStatus::CONNECTED &&
            member->sessionId == session.connectionId &&
            member->socketHandle == session.socketHandle;
    }

    // ========================================
    // KREIRANJE NOTIFIKACIJE
    // ========================================

    bool OperationProcessor::BuildNotification(
        const Group* group,
        bool changed,
        OperationOutcome& outcome)
    {
        if (!changed || group == nullptr)
            return true;

        std::size_t count =
            group->GetConsensusCount();

        // Prazan konsenzus se ne objavljuje.
        if (count == 0)
            return true;

        if (count > Protocol::MAX_TERMS)
            return false;

        std::uint32_t terms[Protocol::MAX_TERMS]{};

        std::size_t used = 0;

        for (std::size_t i = 0;
            i < group->GetTermCount();
            ++i)
        {
            if (group->IsConsensusTerm(i))
            {
                terms[used++] =
                    static_cast<std::uint32_t>(i);
            }
        }

        if (used != count)
            return false;

        if (!OperationCodec::BuildConsensusNotify(
            static_cast<std::uint16_t>(used),
            terms,
            outcome.notificationFrame,
            sizeof(outcome.notificationFrame),
            outcome.notificationLength))
        {
            return false;
        }

        std::memcpy(
            outcome.notificationGroup,
            group->GetName(),
            std::strlen(group->GetName()) + 1);

        outcome.hasNotification = true;

        return true;
    }

    // ========================================
    // GLAVNA OBRADA ZAHTEVA
    // ========================================

    bool OperationProcessor::ProcessFrame(
        ConnectionSession& session,
        const std::uint8_t* frame,
        std::size_t frameLength,
        OperationOutcome& outcome)
    {
        outcome = OperationOutcome{};

        Protocol::Header header{};

        const std::uint8_t* payload = nullptr;

        std::size_t consumed = 0;

        // Provera kompletnog TCP okvira.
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

        // Server sme da obradjuje samo zahteve.
        switch (header.type)
        {
        case Protocol::MessageType::CONNECT:
        case Protocol::MessageType::SEND_TERMS:
        case Protocol::MessageType::GET_BEST_TERMS:
        case Protocol::MessageType::ADD:
        case Protocol::MessageType::DELETE_MEMBER:
            break;

        default:
            return false;
        }

        OperationCodec::Request request{};

        OperationCodec::DecodeResult decode =
            OperationCodec::DecodeRequest(
                frame,
                frameLength,
                request);

        OperationCodec::Response response{};

        response.operation = header.type;
        response.status = Protocol::Status::OK;

        Group* notificationGroup = nullptr;

        bool consensusChanged = false;

        // ====================================
        // PROVERA ZAHTEVA
        // ====================================

        if (decode != OperationCodec::DecodeResult::OK)
        {
            response.status =
                decode == OperationCodec::DecodeResult::INVALID_TERM
                ? Protocol::Status::INVALID_TERM
                : Protocol::Status::INVALID_REQUEST;
        }
        else
        {
            // Jedna obrada konkretne sesije
            // u datom trenutku.
            EnterCriticalSection(&session.lock);

            if (!IsValid() ||
                session.connectionId == 0 ||
                session.socketHandle ==
                static_cast<std::uintptr_t>(-1))
            {
                response.status =
                    Protocol::Status::INVALID_REQUEST;
            }
            else
            {
                switch (request.operation)
                {
                    // ============================
                    // CONNECT
                    // ============================

                case Protocol::MessageType::CONNECT:
                {
                    if (session.connected)
                    {
                        response.status =
                            Protocol::Status::ALREADY_EXISTS;

                        break;
                    }

                    const Group* connectedGroup = nullptr;

                    EnterCriticalSection(&registryLock);

                    RegistryResult result = registry.Connect(
                        request.groupName,
                        request.processName,
                        session.connectionId,
                        session.socketHandle,
                        connectedGroup);

                    LeaveCriticalSection(&registryLock);

                    response.status =
                        MapRegistryResult(result);

                    if (result != RegistryResult::OK ||
                        connectedGroup == nullptr)
                    {
                        break;
                    }

                    // Uspesan CONNECT vezuje
                    // identitet za serversku sesiju.
                    session.connected = true;

                    std::memcpy(
                        session.groupName,
                        request.groupName,
                        std::strlen(request.groupName) + 1);

                    std::memcpy(
                        session.processName,
                        request.processName,
                        std::strlen(request.processName) + 1);

                    response.memberStatus =
                        OperationCodec::MEMBER_CONNECTED;

                    // Trenutni zajednicki termini.
                    std::size_t count =
                        connectedGroup->GetConsensusCount();

                    response.termCount =
                        static_cast<std::uint16_t>(count);

                    std::size_t used = 0;

                    for (std::size_t i = 0;
                        i < connectedGroup->GetTermCount();
                        ++i)
                    {
                        if (connectedGroup->IsConsensusTerm(i))
                        {
                            response.terms[used++] =
                                static_cast<std::uint32_t>(i);
                        }
                    }

                    break;
                }

                // ============================
                // ADD
                // ============================

                case Protocol::MessageType::ADD:
                {
                    Group* group =
                        FindGroup(session.groupName);

                    if (!ValidSessionMember(session, group))
                    {
                        response.status =
                            Protocol::Status::NOT_IN_GROUP;

                        break;
                    }

                    EnterCriticalSection(&registryLock);

                    RegistryResult result = registry.Add(
                        session.groupName,
                        session.processName,
                        session.connectionId,
                        request.targetName);

                    LeaveCriticalSection(&registryLock);

                    response.status =
                        MapRegistryResult(result);

                    if (result == RegistryResult::OK)
                    {
                        response.memberStatus =
                            OperationCodec::MEMBER_PENDING;
                    }

                    break;
                }

                // ============================
                // SEND_TERMS
                // ============================

                case Protocol::MessageType::SEND_TERMS:
                {
                    Group* group =
                        FindGroup(session.groupName);

                    if (!ValidSessionMember(session, group))
                    {
                        response.status =
                            Protocol::Status::NOT_IN_GROUP;

                        break;
                    }

                    int terms[Protocol::MAX_TERMS]{};

                    bool validTerms = true;

                    for (std::size_t i = 0;
                        i < request.termCount;
                        ++i)
                    {
                        if (request.terms[i] >=
                            group->GetTermCount())
                        {
                            validTerms = false;

                            break;
                        }

                        terms[i] =
                            static_cast<int>(
                                request.terms[i]);
                    }

                    if (!validTerms)
                    {
                        response.status =
                            Protocol::Status::INVALID_TERM;

                        break;
                    }

                    std::size_t accepted = 0;

                    bool notify = false;

                    bool success = group->SendTerms(
                        session.processName,
                        static_cast<int>(request.termCount),
                        terms,
                        accepted,
                        notify);

                    if (!success)
                    {
                        response.status =
                            Protocol::Status::INTERNAL_ERROR;

                        break;
                    }

                    response.acceptedUniqueCount =
                        static_cast<std::uint16_t>(accepted);

                    notificationGroup = group;
                    consensusChanged = notify;

                    break;
                }

                // ============================
                // GET_BEST_TERMS
                // ============================

                case Protocol::MessageType::GET_BEST_TERMS:
                {
                    Group* group =
                        FindGroup(session.groupName);

                    if (!ValidSessionMember(session, group))
                    {
                        response.status =
                            Protocol::Status::NOT_IN_GROUP;

                        break;
                    }

                    int bestTerms[Protocol::MAX_TERMS]{};

                    std::size_t bestCount = 0;
                    std::size_t maxVotes = 0;

                    bool success = group->GetBestTerms(
                        session.processName,
                        bestTerms,
                        Protocol::MAX_TERMS,
                        bestCount,
                        maxVotes);

                    // Ispravljeno:
                    // Zagrade oko max sprecavaju
                    // konflikt sa Windows makroom.
                    if (!success ||
                        bestCount > Protocol::MAX_TERMS ||
                        maxVotes >
                        (std::numeric_limits<std::uint32_t>::max)())
                    {
                        response.status =
                            Protocol::Status::INTERNAL_ERROR;

                        break;
                    }

                    response.maxVotes =
                        static_cast<std::uint32_t>(maxVotes);

                    response.termCount =
                        static_cast<std::uint16_t>(bestCount);

                    for (std::size_t i = 0;
                        i < bestCount;
                        ++i)
                    {
                        response.terms[i] =
                            static_cast<std::uint32_t>(
                                bestTerms[i]);
                    }

                    break;
                }

                // ============================
                // DELETE
                // ============================

                case Protocol::MessageType::DELETE_MEMBER:
                {
                    Group* group =
                        FindGroup(session.groupName);

                    if (!ValidSessionMember(session, group))
                    {
                        response.status =
                            Protocol::Status::NOT_IN_GROUP;

                        break;
                    }

                    DeletedMemberInfo deleted{};

                    bool notify = false;

                    DeleteResult result =
                        group->DeleteMember(
                            session.processName,
                            session.connectionId,
                            request.targetName,
                            deleted,
                            notify);

                    response.status =
                        MapDeleteResult(result);

                    if (result != DeleteResult::OK)
                    {
                        break;
                    }

                    // Podaci o obrisanoj sesiji.
                    outcome.deletedWasConnected =
                        deleted.wasConnected;

                    outcome.deletedSessionId =
                        deleted.sessionId;

                    outcome.deletedSocketHandle =
                        deleted.socketHandle;

                    notificationGroup = group;

                    consensusChanged = notify;

                    // Samobrisanje ne zatvara TCP.
                    if (std::strcmp(
                        session.processName,
                        request.targetName) == 0)
                    {
                        session.connected = false;

                        session.groupName[0] = '\0';
                        session.processName[0] = '\0';
                    }

                    break;
                }

                // ============================
                // NEPOZNATA OPERACIJA
                // ============================

                default:
                {
                    response.status =
                        Protocol::Status::INVALID_REQUEST;

                    break;
                }
                }
            }

            // Priprema notifikacije pre
            // naredne promene stanja grupe.
            bool notificationOk = BuildNotification(
                notificationGroup,
                consensusChanged,
                outcome);

            LeaveCriticalSection(&session.lock);

            if (!notificationOk)
                return false;
        }

        // ====================================
        // FORMIRANJE RESPONSE PORUKE
        // ====================================

        outcome.status = response.status;

        return OperationCodec::BuildResponse(
            header.requestId,
            response,
            outcome.responseFrame,
            sizeof(outcome.responseFrame),
            outcome.responseLength);
    }

    // ========================================
    // DISCONNECT
    // ========================================

    bool OperationProcessor::Disconnect(
        ConnectionSession& session)
    {
        EnterCriticalSection(&session.lock);

        // Konekcija vec nema aktivno clanstvo.
        if (!session.connected)
        {
            LeaveCriticalSection(&session.lock);

            return true;
        }

        Group* group =
            FindGroup(session.groupName);

        bool disconnected = false;

        if (group != nullptr)
        {
            disconnected = group->DisconnectMember(
                session.processName,
                session.connectionId);
        }

        // TCP prekid ne uklanja clana i glasove.
        session.connected = false;

        session.groupName[0] = '\0';
        session.processName[0] = '\0';

        LeaveCriticalSection(&session.lock);

        return disconnected;
    }
}
