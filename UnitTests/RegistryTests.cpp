
#include <cstdio>
#include <cstring>

#include "GroupRegistry.h"

static int registryFailed = 0;

static void CheckRegistry(bool condition, const char* name)
{
    std::printf("[%s] %s\n",
        condition ? "PASS" : "FAIL", name);

    if (!condition)
        registryFailed++;
}

int RunRegistryTests()
{
    registryFailed = 0;

    std::printf("\n--- REGISTRY TESTOVI ---\n");

    // Test 1: Kreiranje registra
    GroupRegistry registry(1000);

    CheckRegistry(registry.IsValid(),
        "Validan registar");

    CheckRegistry(registry.GetGroupCount() == 0,
        "Pocetno nema grupa");

    CheckRegistry(registry.FindGroup("G1") == nullptr,
        "Nepostojeca grupa");

    // Test 2: Prvi CONNECT
    const Group* connected = nullptr;

    RegistryResult result = registry.Connect(
        "G1", "Ana", 1, 100, connected);

    CheckRegistry(result == RegistryResult::OK,
        "Prvi CONNECT uspesan");

    CheckRegistry(connected != nullptr &&
        connected->GetMemberCount() == 1,
        "Prvi CONNECT kreira clana");

    CheckRegistry(registry.GetGroupCount() == 1,
        "Registar sadrzi jednu grupu");

    CheckRegistry(connected != nullptr &&
        connected->GetTermCount() == 1000,
        "Broj termina iz konfiguracije");

    const Member* ana =
        connected != nullptr
        ? connected->FindMember("Ana") : nullptr;

    CheckRegistry(ana != nullptr &&
        ana->status == MemberStatus::CONNECTED &&
        ana->sessionId == 1,
        "Prvi clan je povezan");

    // Test 3: Nepoznat clan ne moze u postojecu grupu
    connected = nullptr;

    result = registry.Connect(
        "G1", "Nepoznat", 2, 200, connected);

    CheckRegistry(
        result == RegistryResult::NOT_IN_GROUP &&
        connected == nullptr,
        "Nepoznat clan odbijen");

    // Test 4: ADD sa pogresnom sesijom
    result = registry.Add(
        "G1", "Ana", 999, "Marko");

    CheckRegistry(
        result == RegistryResult::NOT_IN_GROUP,
        "Pogresna sesija ne moze dodati clana");

    // Test 5: ADD sa ispravnom sesijom
    result = registry.Add(
        "G1", "Ana", 1, "Marko");

    CheckRegistry(result == RegistryResult::OK,
        "Dodavanje Marka");

    const Group* g1 = registry.FindGroup("G1");
    const Member* marko =
        g1 != nullptr ? g1->FindMember("Marko") : nullptr;

    CheckRegistry(g1 != nullptr &&
        g1->GetMemberCount() == 2,
        "Pending clan ulazi u broj clanova");

    CheckRegistry(marko != nullptr &&
        marko->status == MemberStatus::PENDING,
        "Novi clan ima PENDING status");

    // Test 6: Duplicirani ADD
    result = registry.Add("G1", "Ana", 1, "Marko");

    CheckRegistry(
        result == RegistryResult::ALREADY_EXISTS,
        "Dupli ADD odbijen");

    // Test 7: CONNECT pending clana
    result = registry.Connect(
        "G1", "Marko", 2, 200, connected);

    CheckRegistry(result == RegistryResult::OK,
        "Pending clan moze da se poveze");

    marko = g1->FindMember("Marko");

    CheckRegistry(marko != nullptr &&
        marko->status == MemberStatus::CONNECTED &&
        marko->sessionId == 2,
        "Marko prelazi u CONNECTED");

    // Test 8: Dupli CONNECT
    result = registry.Connect(
        "G1", "Marko", 3, 300, connected);

    CheckRegistry(
        result == RegistryResult::ALREADY_EXISTS,
        "Dupla konekcija odbijena");

    // Test 9: Clan ne moze dodavati u tudju grupu
    result = registry.Add(
        "G1", "Nepoznat", 5, "Petar");

    CheckRegistry(
        result == RegistryResult::NOT_IN_GROUP,
        "Nepostojeci pozivalac odbijen");

    // Test 10: Druga grupa
    result = registry.Connect(
        "G2", "Ana", 10, 1000, connected);

    CheckRegistry(
        result == RegistryResult::OK &&
        registry.GetGroupCount() == 2,
        "Kreiranje druge grupe");

    CheckRegistry(
        registry.FindGroup("G1") !=
        registry.FindGroup("G2"),
        "Grupe su nezavisne");

    result = registry.Add(
        "G2", "Ana", 1, "Petar");

    CheckRegistry(
        result == RegistryResult::NOT_IN_GROUP,
        "Sesija prve grupe ne vazi u drugoj");

    // Test 11: Nevalidni zahtevi
    result = registry.Connect(
        "", "Ana", 11, 1100, connected);

    CheckRegistry(
        result == RegistryResult::INVALID_REQUEST,
        "Prazno ime grupe odbijeno");

    result = registry.Connect(
        "G3", nullptr, 11, 1100, connected);

    CheckRegistry(
        result == RegistryResult::INVALID_REQUEST,
        "Null ime clana odbijeno");

    result = registry.Connect(
        "G3", "Ana", 0, 1100, connected);

    CheckRegistry(
        result == RegistryResult::INVALID_REQUEST,
        "Nulta sesija odbijena");

    result = registry.Add(
        "G1", "Ana", 1, "");

    CheckRegistry(
        result == RegistryResult::INVALID_REQUEST,
        "ADD sa praznim imenom odbijen");

    CheckRegistry(registry.GetGroupCount() == 2,
        "Nevalidni zahtevi ne kreiraju grupe");

    // Test 12: Nevalidna konfiguracija
    GroupRegistry invalidZero(0);
    GroupRegistry invalidLarge(1001);

    CheckRegistry(
        !invalidZero.IsValid() &&
        !invalidLarge.IsValid(),
        "Nevalidan broj termina odbijen");

    // Test 13: Veci broj grupa
    GroupRegistry largeRegistry(100);
    char groupName[32];

    bool allCreated = true;

    for (int i = 0; i < 100; i++)
    {
        std::snprintf(
            groupName, sizeof(groupName), "Grupa_%d", i);

        const Group* created = nullptr;

        if (largeRegistry.Connect(
            groupName, "Prvi", i + 1,
            static_cast<std::uintptr_t>(i + 100),
            created) != RegistryResult::OK)
        {
            allCreated = false;
            break;
        }
    }

    CheckRegistry(allCreated,
        "Kreiranje 100 grupa");

    CheckRegistry(largeRegistry.GetGroupCount() == 100,
        "Registar cuva 100 grupa");

    bool allFound = true;

    for (int i = 0; i < 100; i++)
    {
        std::snprintf(
            groupName, sizeof(groupName), "Grupa_%d", i);

        if (largeRegistry.FindGroup(groupName) == nullptr)
        {
            allFound = false;
            break;
        }
    }

    CheckRegistry(allFound,
        "Pronalazenje svih 100 grupa");

    std::printf(
        "Neuspesnih Registry testova: %d\n",
        registryFailed);

    return registryFailed;
}
