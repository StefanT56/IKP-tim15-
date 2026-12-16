
#pragma once
#include <cstddef>
#include <cstdint>
#include "BitSet.h"

enum class MemberStatus { PENDING, CONNECTED };

struct Member {
    char processName[65];
    MemberStatus status;
    std::uint64_t sessionId;
    std::uintptr_t socketHandle;
    BitSet selectedTerms;
    Member* next;

    explicit Member(size_t termCount)
        : processName{}, status(MemberStatus::PENDING),
        sessionId(0),
        socketHandle(static_cast<std::uintptr_t>(-1)),
        selectedTerms(termCount), next(nullptr) {
    }
};

// Informacije o obrisanoj aktivnoj sesiji.
// Mrezni sloj koristi ih da ukloni vezu sa grupom,
// ali NE zatvara automatski TCP soket.
struct DeletedMemberInfo {
    bool wasConnected;
    std::uint64_t sessionId;
    std::uintptr_t socketHandle;
};

enum class DeleteResult {
    OK,
    INVALID_REQUEST,
    NOT_IN_GROUP,
    NOT_FOUND
};

class Group {
private:
    static constexpr size_t MAX_TERMS = 1000;

    char groupName[65];
    size_t termCount;
    size_t memberCount;
    Member* members;

    size_t voteCounts[MAX_TERMS];
    BitSet lastPublishedConsensus;
    bool valid;

    static bool ValidName(const char* name);
    Member* FindMemberMutable(const char* processName);
    bool RefreshConsensus();

public:
    Group(const char* name, size_t terms);
    ~Group();

    Group(const Group&) = delete;
    Group& operator=(const Group&) = delete;

    bool IsValid() const;
    const char* GetName() const;
    size_t GetTermCount() const;
    size_t GetMemberCount() const;

    bool AddPendingMember(const char* processName);

    const Member* FindMember(
        const char* processName) const;

    bool ConnectMember(
        const char* processName,
        std::uint64_t sessionId,
        std::uintptr_t socketHandle);

    bool DisconnectMember(
        const char* processName,
        std::uint64_t sessionId);

    // Pozivalac mora imati aktivno clanstvo
    // i ispravan sessionId.
    // Brisanje sebe i drugog clana je dozvoljeno.
    DeleteResult DeleteMember(
        const char* requesterName,
        std::uint64_t requesterSessionId,
        const char* targetName,
        DeletedMemberInfo& deleted,
        bool& notifyConsensus);

    bool SendTerms(
        const char* processName,
        int count,
        const int* terms,
        size_t& acceptedUniqueCount,
        bool& notifyConsensus);

    // Vraca sve termine sa najvise glasova,
    // sortirane po ID-ju.
    // Ne upisuje delimicne rezultate ako
    // je izlazni bafer premali.
    bool GetBestTerms(
        const char* processName,
        int* outputTerms,
        size_t outputCapacity,
        size_t& resultCount,
        size_t& maxVotes) const;

    size_t GetVoteCount(size_t termId) const;
    size_t GetConsensusCount() const;
    bool IsConsensusTerm(size_t termId) const;
};
