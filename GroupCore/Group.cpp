
#include "Group.h"
#include <cstring>
#include <new>

bool Group::ValidName(const char* name) {
    if (name == nullptr) return false;
    size_t length = 0;
    while (length <= 64 && name[length] != '\0') length++;
    return length >= 1 && length <= 64;
}

Group::Group(const char* name, size_t terms)
    : groupName{}, termCount(terms), memberCount(0),
    members(nullptr), voteCounts{},
    lastPublishedConsensus(terms), valid(false) {
    if (!ValidName(name) ||
        !lastPublishedConsensus.IsValid()) return;

    std::memcpy(groupName, name, std::strlen(name) + 1);
    valid = true;
}

Group::~Group() {
    Member* current = members;

    while (current != nullptr) {
        Member* next = current->next;
        delete current;
        current = next;
    }

    members = nullptr;
    memberCount = 0;
}

bool Group::IsValid() const {
    return valid;
}

const char* Group::GetName() const {
    return groupName;
}

size_t Group::GetTermCount() const {
    return termCount;
}

size_t Group::GetMemberCount() const {
    return memberCount;
}

Member* Group::FindMemberMutable(const char* processName) {
    if (!valid || !ValidName(processName))
        return nullptr;

    Member* current = members;

    while (current != nullptr) {
        if (std::strcmp(current->processName,
            processName) == 0)
            return current;

        current = current->next;
    }

    return nullptr;
}

const Member* Group::FindMember(
    const char* processName) const {

    if (!valid || !ValidName(processName))
        return nullptr;

    const Member* current = members;

    while (current != nullptr) {
        if (std::strcmp(current->processName,
            processName) == 0)
            return current;

        current = current->next;
    }

    return nullptr;
}

bool Group::AddPendingMember(const char* processName) {
    if (!valid || !ValidName(processName) ||
        FindMember(processName))
        return false;

    Member* newMember =
        new (std::nothrow) Member(termCount);

    if (!newMember) return false;

    std::memcpy(newMember->processName,
        processName,
        std::strlen(processName) + 1);

    newMember->next = members;
    members = newMember;
    memberCount++;

    lastPublishedConsensus.Clear();
    return true;
}

bool Group::ConnectMember(
    const char* processName,
    std::uint64_t sessionId,
    std::uintptr_t socketHandle) {

    if (!valid || !ValidName(processName) ||
        sessionId == 0 ||
        socketHandle ==
        static_cast<std::uintptr_t>(-1))
        return false;

    Member* member = FindMemberMutable(processName);

    if (!member ||
        member->status == MemberStatus::CONNECTED)
        return false;

    member->status = MemberStatus::CONNECTED;
    member->sessionId = sessionId;
    member->socketHandle = socketHandle;

    return true;
}

bool Group::DisconnectMember(
    const char* processName,
    std::uint64_t sessionId) {

    Member* member = FindMemberMutable(processName);

    if (!member ||
        member->status != MemberStatus::CONNECTED ||
        member->sessionId != sessionId)
        return false;

    member->status = MemberStatus::PENDING;
    member->socketHandle =
        static_cast<std::uintptr_t>(-1);

    return true;
}

bool Group::RefreshConsensus() {
    BitSet newConsensus(termCount);

    if (memberCount > 0) {
        for (size_t i = 0; i < termCount; i++) {
            if (voteCounts[i] == memberCount)
                newConsensus.Set(i);
        }
    }

    bool changed =
        newConsensus.Count() !=
        lastPublishedConsensus.Count();

    if (!changed) {
        for (size_t i = 0; i < termCount; i++) {
            if (newConsensus.Contains(i) !=
                lastPublishedConsensus.Contains(i)) {
                changed = true;
                break;
            }
        }
    }

    bool notify =
        changed && !newConsensus.IsEmpty();

    lastPublishedConsensus = newConsensus;
    return notify;
}

bool Group::SendTerms(
    const char* processName,
    int count,
    const int* terms,
    size_t& acceptedUniqueCount,
    bool& notifyConsensus) {

    acceptedUniqueCount = 0;
    notifyConsensus = false;

    if (!valid || !ValidName(processName) ||
        count < 0 || count > 1000 ||
        (count > 0 && terms == nullptr))
        return false;

    Member* member = FindMemberMutable(processName);

    if (!member ||
        member->status != MemberStatus::CONNECTED)
        return false;

    BitSet newChoices(termCount);

    for (int i = 0; i < count; i++) {
        if (terms[i] < 0 ||
            static_cast<size_t>(terms[i]) >= termCount)
            return false;

        newChoices.Set(static_cast<size_t>(terms[i]));
    }

    acceptedUniqueCount = newChoices.Count();

    for (size_t i = 0; i < termCount; i++) {
        bool oldSelected =
            member->selectedTerms.Contains(i);

        bool newSelected = newChoices.Contains(i);

        if (oldSelected && !newSelected)
            voteCounts[i]--;
        else if (!oldSelected && newSelected)
            voteCounts[i]++;
    }

    member->selectedTerms = newChoices;
    notifyConsensus = RefreshConsensus();

    return true;
}

bool Group::GetBestTerms(
    const char* processName,
    int* outputTerms,
    size_t outputCapacity,
    size_t& resultCount,
    size_t& maxVotes) const {

    resultCount = 0;
    maxVotes = 0;

    const Member* member = FindMember(processName);

    if (!member ||
        member->status != MemberStatus::CONNECTED)
        return false;

    // Najveci broj glasova, bez izmene grupe.
    for (size_t i = 0; i < termCount; i++) {
        if (voteCounts[i] > maxVotes)
            maxVotes = voteCounts[i];
    }

    // Bez glasova vraca praznu listu.
    if (maxVotes == 0)
        return true;

    // Prebroj rezultate pre upisa u niz.
    size_t requiredCount = 0;

    for (size_t i = 0; i < termCount; i++) {
        if (voteCounts[i] == maxVotes)
            requiredCount++;
    }

    if (outputTerms == nullptr ||
        outputCapacity < requiredCount) {
        maxVotes = 0;
        return false;
    }

    // Rastući redosled po ID-ju.
    for (size_t i = 0; i < termCount; i++) {
        if (voteCounts[i] == maxVotes) {
            outputTerms[resultCount++] =
                static_cast<int>(i);
        }
    }

    return true;
}

size_t Group::GetVoteCount(size_t termId) const {
    if (!valid || termId >= termCount)
        return 0;

    return voteCounts[termId];
}

size_t Group::GetConsensusCount() const {
    return valid ? lastPublishedConsensus.Count() : 0;
}

bool Group::IsConsensusTerm(size_t termId) const {
    return valid &&
        termId < termCount &&
        lastPublishedConsensus.Contains(termId);
}

// Brisanje clana i njegovih izbora.
// TCP konekcija ostaje otvorena.
DeleteResult Group::DeleteMember(
    const char* requesterName,
    std::uint64_t requesterSessionId,
    const char* targetName,
    DeletedMemberInfo& deleted,
    bool& notifyConsensus) {

    deleted.wasConnected = false;
    deleted.sessionId = 0;
    deleted.socketHandle =
        static_cast<std::uintptr_t>(-1);
    notifyConsensus = false;

    if (!valid ||
        !ValidName(requesterName) ||
        !ValidName(targetName) ||
        requesterSessionId == 0) {
        return DeleteResult::INVALID_REQUEST;
    }

    // Identitet dolazi iz serverske sesije.
    const Member* requester = FindMember(requesterName);

    if (requester == nullptr ||
        requester->status != MemberStatus::CONNECTED ||
        requester->sessionId != requesterSessionId) {
        return DeleteResult::NOT_IN_GROUP;
    }

    // Pronalazenje ciljnog clana.
    Member* previous = nullptr;
    Member* target = members;

    while (target != nullptr &&
        std::strcmp(target->processName,
            targetName) != 0) {
        previous = target;
        target = target->next;
    }

    if (target == nullptr)
        return DeleteResult::NOT_FOUND;

    // Sacuvaj sesiju pre brisanja.
    deleted.wasConnected =
        target->status == MemberStatus::CONNECTED;

    if (deleted.wasConnected) {
        deleted.sessionId = target->sessionId;
        deleted.socketHandle = target->socketHandle;
    }

    // Ukloni sve glasove ciljnog clana.
    for (size_t i = 0; i < termCount; ++i) {
        if (target->selectedTerms.Contains(i)) {
            --voteCounts[i];
        }
    }

    // Ukloni clana iz povezane liste.
    if (previous == nullptr)
        members = target->next;
    else
        previous->next = target->next;

    delete target;
    --memberCount;

    // Ponovna provera konsenzusa.
    notifyConsensus = RefreshConsensus();

    return DeleteResult::OK;
}
