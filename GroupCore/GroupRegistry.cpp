
#include "GroupRegistry.h"

#include <cstring>
#include <new>

// Provera imena duzine od 1 do 64 bajta.
bool GroupRegistry::ValidName(const char* name)
{
    if (name == nullptr)
        return false;

    size_t length = 0;

    while (length <= 64 && name[length] != '\0')
        length++;

    return length >= 1 && length <= 64;
}

// Kreiranje registra.
// Broj termina definisan je serverskom konfiguracijom.
GroupRegistry::GroupRegistry(size_t termCount)
    : groups(257),
    ownedGroups(nullptr),
    configuredTermCount(termCount),
    groupCount(0)
{
}

// Oslobadjanje svih grupa i njihove memorije.
GroupRegistry::~GroupRegistry()
{
    GroupNode* current = ownedGroups;

    while (current != nullptr)
    {
        GroupNode* next = current->next;

        delete current->group;
        delete current;

        current = next;
    }

    ownedGroups = nullptr;
    groupCount = 0;

    // HashMap sama oslobadja svoje cvorove
    // i kopije kljuceva u svom destruktoru.
}

bool GroupRegistry::IsValid() const
{
    return configuredTermCount >= 1 &&
        configuredTermCount <= 1000 &&
        groups.IsValid();
}

size_t GroupRegistry::GetGroupCount() const
{
    return groupCount;
}

// Pronalazenje grupe pomocu HashMap strukture.
const Group* GroupRegistry::FindGroup(
    const char* groupName) const
{
    if (!IsValid() || !ValidName(groupName))
        return nullptr;

    return static_cast<const Group*>(
        groups.Find(groupName)
        );
}

// Povezivanje clana sa grupom.
RegistryResult GroupRegistry::Connect(
    const char* groupName,
    const char* processName,
    std::uint64_t sessionId,
    std::uintptr_t socketHandle,
    const Group*& connectedGroup)
{
    connectedGroup = nullptr;

    if (!IsValid() ||
        !ValidName(groupName) ||
        !ValidName(processName) ||
        sessionId == 0 ||
        socketHandle ==
        static_cast<std::uintptr_t>(-1))
    {
        return RegistryResult::INVALID_REQUEST;
    }

    Group* group = static_cast<Group*>(
        groups.Find(groupName)
        );

    // Grupa vec postoji.
    if (group != nullptr)
    {
        const Member* member =
            group->FindMember(processName);

        // Nepoznat clan ne moze sam da udje
        // u postojecu grupu.
        if (member == nullptr)
            return RegistryResult::NOT_IN_GROUP;

        // Dupla aktivna konekcija nije dozvoljena.
        if (member->status == MemberStatus::CONNECTED)
            return RegistryResult::ALREADY_EXISTS;

        if (!group->ConnectMember(
            processName, sessionId, socketHandle))
        {
            return RegistryResult::INTERNAL_ERROR;
        }

        connectedGroup = group;
        return RegistryResult::OK;
    }

    // Prvi CONNECT kreira grupu.
    Group* newGroup = new (std::nothrow)
        Group(groupName, configuredTermCount);

    if (newGroup == nullptr)
        return RegistryResult::INTERNAL_ERROR;

    if (!newGroup->IsValid())
    {
        delete newGroup;
        return RegistryResult::INTERNAL_ERROR;
    }

    // Prvi clan se automatski dodaje
    // i odmah povezuje.
    if (!newGroup->AddPendingMember(processName) ||
        !newGroup->ConnectMember(
            processName, sessionId, socketHandle))
    {
        delete newGroup;
        return RegistryResult::INTERNAL_ERROR;
    }

    // Lista vlasnistva nad grupama.
    GroupNode* node = new (std::nothrow) GroupNode;

    if (node == nullptr)
    {
        delete newGroup;
        return RegistryResult::INTERNAL_ERROR;
    }

    node->group = newGroup;
    node->next = nullptr;

    // Tek kada je grupa potpuno spremna,
    // upisujemo je u registar.
    if (!groups.Insert(groupName, newGroup))
    {
        delete node;
        delete newGroup;
        return RegistryResult::INTERNAL_ERROR;
    }

    node->next = ownedGroups;
    ownedGroups = node;

    groupCount++;
    connectedGroup = newGroup;

    return RegistryResult::OK;
}

// Dodavanje clana u postojecu grupu.
RegistryResult GroupRegistry::Add(
    const char* groupName,
    const char* requesterName,
    std::uint64_t requesterSessionId,
    const char* newProcessName)
{
    if (!IsValid() ||
        !ValidName(groupName) ||
        !ValidName(requesterName) ||
        !ValidName(newProcessName) ||
        requesterSessionId == 0)
    {
        return RegistryResult::INVALID_REQUEST;
    }

    Group* group = static_cast<Group*>(
        groups.Find(groupName)
        );

    if (group == nullptr)
        return RegistryResult::NOT_FOUND;

    // Pozivalac mora biti povezani clan grupe.
    const Member* requester =
        group->FindMember(requesterName);

    if (requester == nullptr ||
        requester->status != MemberStatus::CONNECTED ||
        requester->sessionId != requesterSessionId)
    {
        return RegistryResult::NOT_IN_GROUP;
    }

    // Clan vec postoji, bez obzira na status.
    if (group->FindMember(newProcessName) != nullptr)
        return RegistryResult::ALREADY_EXISTS;

    // Novi clan odmah ulazi u memberCount.
    if (!group->AddPendingMember(newProcessName))
        return RegistryResult::INTERNAL_ERROR;

    return RegistryResult::OK;
}
