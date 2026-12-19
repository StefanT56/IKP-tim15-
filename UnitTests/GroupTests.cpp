
#include <cstdio>
#include <cstring>
#include "Group.h"

static int groupFailed = 0;

static void CheckGroup(bool condition, const char* name)
{
    if (condition)
        printf("[PASS] %s\n", name);
    else
    {
        printf("[FAIL] %s\n", name);
        groupFailed++;
    }
}

int RunGroupTests()
{
    groupFailed = 0;

    printf("\n--- GROUP TESTOVI ---\n");

    // Test 1: Kreiranje grupe
    Group group("Dispeceri", 1000);

    CheckGroup(group.IsValid(), "Validna grupa");
    CheckGroup(
        std::strcmp(group.GetName(), "Dispeceri") == 0,
        "Naziv grupe"
    );

    CheckGroup(group.GetTermCount() == 1000,
        "Broj termina");

    CheckGroup(group.GetMemberCount() == 0,
        "Pocetni broj clanova");

    // Test 2: Dodavanje pending clanova
    CheckGroup(group.AddPendingMember("Ana"),
        "Dodavanje Ane");

    CheckGroup(group.AddPendingMember("Marko"),
        "Dodavanje Marka");

    CheckGroup(group.GetMemberCount() == 2,
        "Dva clana u grupi");

    // Test 3: Pronalazenje clanova
    const Member* ana = group.FindMember("Ana");

    CheckGroup(ana != nullptr,
        "Pronalazenje Ane");

    CheckGroup(
        ana != nullptr &&
        ana->status == MemberStatus::PENDING,
        "Ana ima PENDING status"
    );

    CheckGroup(
        ana != nullptr && ana->selectedTerms.IsEmpty(),
        "Pending clan nema izbore"
    );

    CheckGroup(
        group.FindMember("Nepostojeci") == nullptr,
        "Nepostojeci clan"
    );

    // Test 4: Duplikati
    CheckGroup(!group.AddPendingMember("Ana"),
        "Odbijanje duplikata");

    CheckGroup(group.GetMemberCount() == 2,
        "Broj clanova ostaje 2");

    // Test 5: Nevalidna imena
    CheckGroup(!group.AddPendingMember(""),
        "Prazno ime clana");

    CheckGroup(!group.AddPendingMember(nullptr),
        "Null ime clana");

    char longName[66];
    std::memset(longName, 'a', 65);
    longName[65] = '\0';

    CheckGroup(!group.AddPendingMember(longName),
        "Ime duze od 64 bajta");

    // Test 6: Granice grupe
    Group invalidZero("Test", 0);
    Group invalidLarge("Test", 1001);
    Group invalidName("", 100);
    Group invalidNull(nullptr, 100);

    CheckGroup(!invalidZero.IsValid(),
        "Grupa sa 0 termina");

    CheckGroup(!invalidLarge.IsValid(),
        "Grupa sa 1001 termina");

    CheckGroup(!invalidName.IsValid(),
        "Grupa sa praznim imenom");

    CheckGroup(!invalidNull.IsValid(),
        "Grupa sa null imenom");

    // Test 7: Veliki broj clanova
    Group largeGroup("VelikaGrupa", 1000);

    char name[32];
    bool added = true;

    for (int i = 0; i < 100; i++)
    {
        std::snprintf(
            name, sizeof(name), "Clan_%d", i
        );

        if (!largeGroup.AddPendingMember(name))
            added = false;
    }

    CheckGroup(added, "Dodavanje 100 clanova");

    CheckGroup(largeGroup.GetMemberCount() == 100,
        "Broj 100 clanova");

    bool foundAll = true;

    for (int i = 0; i < 100; i++)
    {
        std::snprintf(
            name, sizeof(name), "Clan_%d", i
        );

        if (largeGroup.FindMember(name) == nullptr)
        {
            foundAll = false;
            break;
        }
    }

    CheckGroup(foundAll,
        "Pronalazenje 100 clanova");

    // Test 8: Pocetni brojac glasova
    CheckGroup(group.GetVoteCount(5) == 0,
        "Pocetni glasovi su 0");

    // Test 9: Povezivanje clanova
    Group connectionGroup("Povezivanje", 100);

    CheckGroup(
        connectionGroup.AddPendingMember("Ana"),
        "Kreiranje pending clana"
    );

    CheckGroup(
        connectionGroup.ConnectMember("Ana", 1, 100),
        "Uspesno povezivanje Ane"
    );

    const Member* connectedAna =
        connectionGroup.FindMember("Ana");

    CheckGroup(
        connectedAna != nullptr &&
        connectedAna->status == MemberStatus::CONNECTED,
        "Ana je CONNECTED"
    );

    CheckGroup(
        connectedAna != nullptr &&
        connectedAna->sessionId == 1,
        "Ispravan sessionId"
    );

    // Test 10: Dupla konekcija
    CheckGroup(
        !connectionGroup.ConnectMember("Ana", 2, 200),
        "Odbijanje duple konekcije"
    );

    // Test 11: Nepostojeci clan
    CheckGroup(
        !connectionGroup.ConnectMember("Marko", 3, 300),
        "Nepostojeci clan ne moze da se poveze"
    );

    // Test 12: Prekid veze
    CheckGroup(
        connectionGroup.DisconnectMember("Ana", 1),
        "Prekid konekcije"
    );

    CheckGroup(
        connectionGroup.GetMemberCount() == 1,
        "Clan ostaje u grupi"
    );

    const Member* disconnectedAna =
        connectionGroup.FindMember("Ana");

    CheckGroup(
        disconnectedAna != nullptr &&
        disconnectedAna->status == MemberStatus::PENDING,
        "Clan nakon prekida nije povezan"
    );

    // Test 13: Ponovno povezivanje
    CheckGroup(
        connectionGroup.ConnectMember("Ana", 4, 400),
        "Ponovno povezivanje"
    );

    // Test 14: Zastarela sesija
    CheckGroup(
        !connectionGroup.DisconnectMember("Ana", 1),
        "Stara sesija ne moze prekinuti novu"
    );

    const Member* reconnectedAna =
        connectionGroup.FindMember("Ana");

    CheckGroup(
        reconnectedAna != nullptr &&
        reconnectedAna->sessionId == 4 &&
        reconnectedAna->status == MemberStatus::CONNECTED,
        "Nova sesija ostaje aktivna"
    );

    // Test 15: Nevalidni podaci
    CheckGroup(
        !connectionGroup.ConnectMember("Ana", 0, 500),
        "Odbijanje nevalidne sesije"
    );

    // Test 16: Prekid sa pogresnim sessionId
    CheckGroup(
        !connectionGroup.DisconnectMember("Ana", 999),
        "Odbijanje pogresnog sessionId"
    );

    CheckGroup(
        connectionGroup.GetMemberCount() == 1,
        "Broj clanova ostaje nepromenjen"
    );

    printf("\nNeuspesnih Group testova: %d\n",
        groupFailed);

    return groupFailed;
}
