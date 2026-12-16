
#pragma once

#include <cstddef>
#include <cstdint>

#include "Group.h"
#include "HashMap.h"

enum class RegistryResult
{
    OK,
    INVALID_REQUEST,
    NOT_IN_GROUP,
    NOT_FOUND,
    ALREADY_EXISTS,
    INTERNAL_ERROR
};

class GroupRegistry
{
private:
    struct GroupNode
    {
        Group* group;
        GroupNode* next;
    };

    HashMap groups;
    GroupNode* ownedGroups;

    size_t configuredTermCount;
    size_t groupCount;

    static bool ValidName(const char* name);

public:
    explicit GroupRegistry(size_t termCount);
    ~GroupRegistry();

    GroupRegistry(const GroupRegistry&) = delete;
    GroupRegistry& operator=(const GroupRegistry&) = delete;

    bool IsValid() const;
    size_t GetGroupCount() const;

    const Group* FindGroup(
        const char* groupName) const;

    // Koristi iskljucivo serverska logika.
    // Pristup HashMap mora biti sinhronizovan.
    // Obrada iste grupe mora biti serijalizovana.
    Group* FindGroupForProcessing(
        const char* groupName)
    {
        if (!IsValid() || !ValidName(groupName))
            return nullptr;

        return static_cast<Group*>(
            groups.Find(groupName));
    }

    RegistryResult Connect(
        const char* groupName,
        const char* processName,
        std::uint64_t sessionId,
        std::uintptr_t socketHandle,
        const Group*& connectedGroup
    );

    RegistryResult Add(
        const char* groupName,
        const char* requesterName,
        std::uint64_t requesterSessionId,
        const char* newProcessName
    );
};
