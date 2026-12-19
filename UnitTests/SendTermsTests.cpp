
#include <cstdio>
#include "Group.h"

static int sendTermsFailed = 0;

static void CheckSendTerms(bool condition, const char* name)
{
    if (condition)
        printf("[PASS] %s\n", name);
    else
    {
        printf("[FAIL] %s\n", name);
        sendTermsFailed++;
    }
}

int RunSendTermsTests()
{
    sendTermsFailed = 0;

    printf("\n--- SEND TERMS TESTOVI ---\n");

    Group group("Glasanje", 10);

    // Test 1: Priprema grupe sa 3 clana
    CheckSendTerms(group.IsValid(),
        "Kreiranje grupe");

    CheckSendTerms(
        group.AddPendingMember("Ana") &&
        group.AddPendingMember("Marko") &&
        group.AddPendingMember("Petar"),
        "Dodavanje tri clana"
    );

    CheckSendTerms(
        group.ConnectMember("Ana", 1, 100) &&
        group.ConnectMember("Marko", 2, 200) &&
        group.ConnectMember("Petar", 3, 300),
        "Povezivanje tri clana"
    );

    CheckSendTerms(group.GetMemberCount() == 3,
        "Ukupno tri clana");

    size_t accepted = 0;
    bool notify = false;

    // Test 2: Ana bira 2, 5, 5, 7
    int anaTerms[] = { 2, 5, 5, 7 };

    bool result = group.SendTerms(
        "Ana", 4, anaTerms, accepted, notify
    );

    CheckSendTerms(result, "Ana salje termine");
    CheckSendTerms(accepted == 3,
        "Duplikat termina 5 se ignorise");

    CheckSendTerms(
        group.GetVoteCount(2) == 1 &&
        group.GetVoteCount(5) == 1 &&
        group.GetVoteCount(7) == 1,
        "Brojaci nakon Aninog glasanja"
    );

    CheckSendTerms(!notify,
        "Jos nema konsenzusa");

    // Test 3: Marko bira 5, 7
    int markoTerms[] = { 5, 7 };

    result = group.SendTerms(
        "Marko", 2, markoTerms, accepted, notify
    );

    CheckSendTerms(result && accepted == 2,
        "Marko salje termine");

    CheckSendTerms(
        group.GetVoteCount(5) == 2 &&
        group.GetVoteCount(7) == 2,
        "Dva glasa za termine 5 i 7"
    );

    CheckSendTerms(!notify,
        "Konsenzus jos ne postoji");

    // Test 4: Petar bira 1, 5, 7
    int petarTerms[] = { 1, 5, 7 };

    result = group.SendTerms(
        "Petar", 3, petarTerms, accepted, notify
    );

    CheckSendTerms(result,
        "Petar salje termine");

    CheckSendTerms(notify,
        "Nastao je novi konsenzus");

    CheckSendTerms(
        group.GetConsensusCount() == 2,
        "Dva zajednicka termina"
    );

    CheckSendTerms(
        group.IsConsensusTerm(5) &&
        group.IsConsensusTerm(7),
        "Zajednicki termini su 5 i 7"
    );

    CheckSendTerms(!group.IsConsensusTerm(2),
        "Termin 2 nije zajednicki");

    // Test 5: Ponovno slanje istih izbora
    result = group.SendTerms(
        "Petar", 3, petarTerms, accepted, notify
    );

    CheckSendTerms(result && !notify,
        "Isti izbori ne salju novu notifikaciju");

    CheckSendTerms(
        group.GetVoteCount(5) == 3 &&
        group.GetVoteCount(7) == 3,
        "Ponovno slanje ne duplira glasove"
    );

    // Test 6: Ana menja svoje izbore
    int anaNewTerms[] = { 2, 5 };

    result = group.SendTerms(
        "Ana", 2, anaNewTerms, accepted, notify
    );

    CheckSendTerms(result && notify,
        "Promena zajednickog skupa");

    CheckSendTerms(
        group.GetVoteCount(7) == 2,
        "Uklonjen Anin glas za termin 7"
    );

    CheckSendTerms(
        group.GetConsensusCount() == 1 &&
        group.IsConsensusTerm(5) &&
        !group.IsConsensusTerm(7),
        "Samo termin 5 je zajednicki"
    );

    // Test 7: Nevalidan termin
    int invalidTerms[] = { 5, 10 };

    result = group.SendTerms(
        "Ana", 2, invalidTerms, accepted, notify
    );

    CheckSendTerms(!result,
        "Odbijanje nevalidnog termina");

    CheckSendTerms(
        accepted == 0 && !notify,
        "Nevalidan zahtev nema rezultat"
    );

    CheckSendTerms(
        group.GetVoteCount(5) == 3 &&
        group.GetVoteCount(7) == 2 &&
        group.GetConsensusCount() == 1,
        "Nevalidan zahtev ne menja stanje"
    );

    const Member* ana = group.FindMember("Ana");

    CheckSendTerms(
        ana != nullptr &&
        ana->selectedTerms.Contains(2) &&
        ana->selectedTerms.Contains(5) &&
        !ana->selectedTerms.Contains(7),
        "Prethodni izbori ostaju sacuvani"
    );

    // Test 8: Ostali nevalidni zahtevi
    int negativeTerms[] = { -1, 5 };

    CheckSendTerms(
        !group.SendTerms("Ana", 2, negativeTerms,
            accepted, notify),
        "Odbijanje negativnog ID-ja"
    );

    CheckSendTerms(
        !group.SendTerms("Ana", 1, nullptr,
            accepted, notify),
        "Odbijanje nullptr liste"
    );

    CheckSendTerms(
        !group.SendTerms("Ana", -1, anaTerms,
            accepted, notify),
        "Odbijanje negativnog count"
    );

    CheckSendTerms(
        !group.SendTerms("Ana", 1001, anaTerms,
            accepted, notify),
        "Odbijanje count preko 1000"
    );

    CheckSendTerms(
        !group.SendTerms("Nepostojeci", 2, anaNewTerms,
            accepted, notify),
        "Odbijanje nepostojeceg clana"
    );

    // Test 9: Prekid veze cuva glasove
    CheckSendTerms(
        group.DisconnectMember("Marko", 2),
        "Prekid Markove veze"
    );

    CheckSendTerms(
        !group.SendTerms("Marko", 2, markoTerms,
            accepted, notify),
        "Nepovezan clan ne moze glasati"
    );

    CheckSendTerms(
        group.GetVoteCount(5) == 3 &&
        group.GetVoteCount(7) == 2,
        "Glasovi ostaju nakon prekida veze"
    );

    CheckSendTerms(
        group.ConnectMember("Marko", 4, 400),
        "Ponovno povezivanje Marka"
    );

    // Test 10: Nestanak konsenzusa
    int markoNewTerms[] = { 7 };

    result = group.SendTerms(
        "Marko", 1, markoNewTerms, accepted, notify
    );

    CheckSendTerms(result && !notify,
        "Nestanak konsenzusa bez notifikacije");

    CheckSendTerms(
        group.GetConsensusCount() == 0 &&
        group.GetVoteCount(5) == 2,
        "Konsenzus je resetovan"
    );

    // Test 11: Ponovno uspostavljanje konsenzusa
    result = group.SendTerms(
        "Marko", 2, markoTerms, accepted, notify
    );

    CheckSendTerms(result && notify,
        "Ponovno uspostavljen konsenzus");

    CheckSendTerms(
        group.GetConsensusCount() == 1 &&
        group.IsConsensusTerm(5),
        "Termin 5 je ponovo zajednicki"
    );

    // Test 12: Pending clan prekida konsenzus
    CheckSendTerms(
        group.AddPendingMember("Nova"),
        "Dodavanje novog pending clana"
    );

    CheckSendTerms(
        group.GetMemberCount() == 4 &&
        group.GetConsensusCount() == 0,
        "Pending clan prekida konsenzus"
    );

    CheckSendTerms(
        group.GetVoteCount(5) == 3,
        "Postojeci glasovi ostaju sacuvani"
    );

    CheckSendTerms(
        group.ConnectMember("Nova", 5, 500),
        "Povezivanje novog clana"
    );

    int noviTerm[] = { 5 };

    result = group.SendTerms(
        "Nova", 1, noviTerm, accepted, notify
    );

    CheckSendTerms(result && notify,
        "Cetvrti clan uspostavlja konsenzus");

    CheckSendTerms(
        group.GetVoteCount(5) == 4 &&
        group.IsConsensusTerm(5),
        "Sva cetiri clana glasala za 5"
    );

    // Test 13: Maksimalno 1000 termina
    Group largeGroup("MaxTermini", 1000);

    CheckSendTerms(
        largeGroup.AddPendingMember("Jedini") &&
        largeGroup.ConnectMember("Jedini", 10, 1000),
        "Priprema velike grupe"
    );

    int allTerms[1000];

    for (int i = 0; i < 1000; i++)
        allTerms[i] = i;

    result = largeGroup.SendTerms(
        "Jedini", 1000, allTerms, accepted, notify
    );

    CheckSendTerms(
        result && accepted == 1000,
        "Slanje svih 1000 termina"
    );

    CheckSendTerms(
        notify && largeGroup.GetConsensusCount() == 1000,
        "Konsenzus za svih 1000 termina"
    );

    // Test 14: Povlacenje svih izbora
    result = largeGroup.SendTerms(
        "Jedini", 0, nullptr, accepted, notify
    );

    CheckSendTerms(
        result && accepted == 0,
        "Povlacenje svih izbora"
    );

    CheckSendTerms(
        !notify &&
        largeGroup.GetConsensusCount() == 0 &&
        largeGroup.GetVoteCount(999) == 0,
        "Povlacenje brise glasove i konsenzus"
    );

    printf("\nNeuspesnih SendTerms testova: %d\n",
        sendTermsFailed);

    return sendTermsFailed;
}
