#include <cstdio>
#include "Group.h"

static int bestFailed = 0;
static void CheckBest(bool ok, const char* name) {
    if (ok) std::printf("[PASS] %s\n", name);
    else { std::printf("[FAIL] %s\n", name); ++bestFailed; }
}

int RunGetBestTermsTests() {
    bestFailed = 0;
    std::printf("\n--- GET BEST TERMS TESTOVI ---\n");
    {
        Group group("Dispeceri", 10);
        int best[10] = { -7 };
        size_t count = 999, maxVotes = 999, accepted = 0;
        bool notify = false;
        CheckBest(group.AddPendingMember("Ana") && group.AddPendingMember("Marko"), "Dva clana");
        CheckBest(group.ConnectMember("Ana", 1, 100) && group.ConnectMember("Marko", 2, 200), "Oba povezana");
        CheckBest(group.GetBestTerms("Ana", nullptr, 0, count, maxVotes) && count == 0 && maxVotes == 0,
            "Bez glasova vraca praznu listu");

        int ana[] = { 7, 5, 5, 2 };
        CheckBest(group.SendTerms("Ana", 4, ana, accepted, notify) && accepted == 3, "Ana glasa bez duplikata");
        CheckBest(group.GetBestTerms("Marko", best, 10, count, maxVotes) && count == 3 && maxVotes == 1 &&
            best[0] == 2 && best[1] == 5 && best[2] == 7, "Izjednaceni termini rastuce");

        int marko[] = { 5 };
        CheckBest(group.SendTerms("Marko", 1, marko, accepted, notify), "Marko glasa");
        CheckBest(group.GetBestTerms("Ana", best, 10, count, maxVotes) && count == 1 && maxVotes == 2 &&
            best[0] == 5, "Jedan termin sa najvise glasova");

        CheckBest(group.AddPendingMember("Petar"), "Dodavanje pending clana");
        CheckBest(!group.GetBestTerms("Petar", best, 10, count, maxVotes) && count == 0 && maxVotes == 0,
            "Pending clan nema pravo upita");
        CheckBest(!group.GetBestTerms("Nepostojeci", best, 10, count, maxVotes), "Nepostojeci clan odbijen");
        CheckBest(!group.GetBestTerms("Ana", nullptr, 10, count, maxVotes), "Odbijanje null izlaza uz glasove");
        int marker = 777;
        CheckBest(!group.GetBestTerms("Ana", &marker, 0, count, maxVotes) && marker == 777 && count == 0,
            "Premali bafer ne menja podatke");
        CheckBest(group.GetVoteCount(5) == 2, "Neuspeo upit ne menja glasove");

        CheckBest(group.SendTerms("Ana", 0, nullptr, accepted, notify) &&
            group.SendTerms("Marko", 0, nullptr, accepted, notify), "Svi povlace izbore");
        CheckBest(group.GetBestTerms("Ana", nullptr, 0, count, maxVotes) && count == 0 && maxVotes == 0,
            "Nakon povlacenja nema najboljeg termina");
    }
    {
        Group group("Velika", 1000);
        int output[1000];
        int input[1000];
        size_t count = 0, maxVotes = 0, accepted = 0;
        bool notify = false;
        CheckBest(group.AddPendingMember("Jedini") && group.ConnectMember("Jedini", 4, 400), "Velika grupa spremna");
        for (int i = 0; i < 1000; ++i) input[i] = i;
        CheckBest(group.SendTerms("Jedini", 1000, input, accepted, notify), "Glasanje za 1000 termina");
        bool ok = group.GetBestTerms("Jedini", output, 1000, count, maxVotes);
        bool sorted = ok && count == 1000 && maxVotes == 1;
        if (sorted) for (int i = 0; i < 1000; ++i) if (output[i] != i) sorted = false;
        CheckBest(sorted, "Svih 1000 termina rastuce");
        output[0] = 12345;
        CheckBest(!group.GetBestTerms("Jedini", output, 999, count, maxVotes) &&
            count == 0 && output[0] == 12345, "Kapacitet 999 se odbija bez delimicnog upisa");
    }
    std::printf("Neuspesnih GetBestTerms testova: %d\n", bestFailed);
    return bestFailed;
}
