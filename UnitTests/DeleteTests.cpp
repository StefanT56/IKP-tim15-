
#include <cstdio>
#include <cstdint>
#include "Group.h"

static int deleteFailed = 0;

static void CheckDelete(
    bool ok,
    const char* description) {

    std::printf("[%s] %s\n",
        ok ? "PASS" : "FAIL",
        description);

    if (!ok)
        ++deleteFailed;
}

static void TestDeleteConnectedAndSelf() {
    Group group("BrisanjeClanova", 10);
    size_t unique = 0;
    bool notify = false;
    DeletedMemberInfo info{};

    CheckDelete(
        group.IsValid() &&
        group.AddPendingMember("Ana") &&
        group.AddPendingMember("Marko") &&
        group.AddPendingMember("Petar"),
        "Kreiranje grupe sa 3 clana"
    );

    CheckDelete(
        group.ConnectMember("Ana", 11, 101) &&
        group.ConnectMember("Marko", 22, 202) &&
        group.ConnectMember("Petar", 33, 303),
        "Povezivanje sva tri clana"
    );

    int ana[] = { 2, 5 };
    int marko[] = { 5 };
    int petar[] = { 1 };

    CheckDelete(
        group.SendTerms("Ana", 2, ana, unique, notify) &&
        group.SendTerms("Marko", 1, marko, unique, notify) &&
        group.SendTerms("Petar", 1, petar, unique, notify),
        "Pocetni glasovi uneti"
    );

    CheckDelete(
        group.GetConsensusCount() == 0 &&
        group.GetVoteCount(5) == 2,
        "Pre brisanja nema konsenzusa"
    );

    DeleteResult result =
        group.DeleteMember("Ana", 11, "Petar",
            info, notify);

    CheckDelete(
        result == DeleteResult::OK && notify,
        "Brisanje Petra uspostavlja konsenzus"
    );

    CheckDelete(
        info.wasConnected &&
        info.sessionId == 33 &&
        info.socketHandle == 303,
        "Server dobija tacnu izbrisanu aktivnu sesiju"
    );

    CheckDelete(
        group.GetMemberCount() == 2 &&
        group.FindMember("Petar") == nullptr &&
        group.GetVoteCount(1) == 0 &&
        group.GetVoteCount(5) == 2 &&
        group.IsConsensusTerm(5),
        "Brisanje skida glasove i oslobadja clana"
    );

    result = group.DeleteMember(
        "Ana", 11, "Marko", info, notify
    );

    CheckDelete(
        result == DeleteResult::OK && notify,
        "Brisanje Marka menja neprazan konsenzus"
    );

    CheckDelete(
        group.GetMemberCount() == 1 &&
        group.GetVoteCount(5) == 1 &&
        group.GetConsensusCount() == 2 &&
        group.IsConsensusTerm(2) &&
        group.IsConsensusTerm(5),
        "Preostali clan ima ispravan konsenzus"
    );

    result = group.DeleteMember(
        "Marko", 22, "Ana", info, notify
    );

    CheckDelete(
        result == DeleteResult::NOT_IN_GROUP &&
        !notify,
        "Obrisani clan ne moze brisati druge"
    );

    result = group.DeleteMember(
        "Ana", 11, "Ana", info, notify
    );

    CheckDelete(
        result == DeleteResult::OK && !notify,
        "Samobrisanje prolazi bez pozitivne notifikacije"
    );

    CheckDelete(
        info.wasConnected &&
        info.sessionId == 11 &&
        info.socketHandle == 101,
        "Samobrisanje vraca sesiju za odjavu bez zatvaranja soketa"
    );

    CheckDelete(
        group.GetMemberCount() == 0 &&
        group.GetConsensusCount() == 0 &&
        group.GetVoteCount(2) == 0 &&
        group.GetVoteCount(5) == 0 &&
        group.FindMember("Ana") == nullptr,
        "Prazna grupa nema glasove ni konsenzus"
    );
}

static void TestPendingAndInvalidRequests() {
    Group group("Pending", 10);
    size_t unique = 0;
    bool notify = false;
    DeletedMemberInfo info{};
    int t[] = { 4 };

    CheckDelete(
        group.AddPendingMember("Ana") &&
        group.AddPendingMember("Marko") &&
        group.ConnectMember("Ana", 11, 111) &&
        group.ConnectMember("Marko", 22, 222),
        "Pocetni clanovi spremni"
    );

    CheckDelete(
        group.SendTerms("Ana", 1, t, unique, notify) &&
        group.SendTerms("Marko", 1, t, unique, notify) &&
        group.IsConsensusTerm(4),
        "Pocetni konsenzus za termin 4"
    );

    CheckDelete(
        group.AddPendingMember("Petar") &&
        group.GetConsensusCount() == 0,
        "Pending clan prekida konsenzus"
    );

    DeleteResult result =
        group.DeleteMember("Ana", 11, "Petar",
            info, notify);

    CheckDelete(
        result == DeleteResult::OK &&
        notify &&
        !info.wasConnected &&
        info.sessionId == 0 &&
        info.socketHandle ==
        static_cast<std::uintptr_t>(-1),
        "Brisanje pending clana vraca konsenzus bez mrezne sesije"
    );

    CheckDelete(
        group.GetMemberCount() == 2 &&
        group.IsConsensusTerm(4) &&
        group.GetVoteCount(4) == 2,
        "Posle brisanja pending clana stanje je ispravno"
    );

    result = group.DeleteMember(
        "Ana", 11, "NemaGa", info, notify
    );

    CheckDelete(
        result == DeleteResult::NOT_FOUND && !notify,
        "Nepostojeci cilj odbijen"
    );

    result = group.DeleteMember(
        "Ana", 99, "Marko", info, notify
    );

    CheckDelete(
        result == DeleteResult::NOT_IN_GROUP && !notify,
        "Pogresna sesija pozivaoca odbijena"
    );

    result = group.DeleteMember(
        "Ana", 0, "Marko", info, notify
    );

    CheckDelete(
        result == DeleteResult::INVALID_REQUEST && !notify,
        "Nulta sesija odbijena"
    );

    result = group.DeleteMember(
        nullptr, 11, "Marko", info, notify
    );

    CheckDelete(
        result == DeleteResult::INVALID_REQUEST,
        "Null ime pozivaoca odbijeno"
    );

    result = group.DeleteMember(
        "Ana", 11, nullptr, info, notify
    );

    CheckDelete(
        result == DeleteResult::INVALID_REQUEST,
        "Null ime cilja odbijeno"
    );

    result = group.DeleteMember(
        "Ana", 11, "", info, notify
    );

    CheckDelete(
        result == DeleteResult::INVALID_REQUEST,
        "Prazno ime cilja odbijeno"
    );

    CheckDelete(
        group.GetMemberCount() == 2 &&
        group.GetVoteCount(4) == 2 &&
        group.IsConsensusTerm(4),
        "Svi nevalidni zahtevi ostavljaju glasove nepromenjene"
    );

    CheckDelete(
        group.DisconnectMember("Ana", 11),
        "Odjava Ane bez brisanja"
    );

    result = group.DeleteMember(
        "Ana", 11, "Marko", info, notify
    );

    CheckDelete(
        result == DeleteResult::NOT_IN_GROUP && !notify,
        "Nepovezan clan ne moze da brise"
    );
}

static void TestListPositionsAndReuse() {
    Group group("Lista", 5);
    DeletedMemberInfo info{};
    bool notify = false;

    CheckDelete(
        group.AddPendingMember("A") &&
        group.AddPendingMember("B") &&
        group.AddPendingMember("C") &&
        group.AddPendingMember("D") &&
        group.ConnectMember("A", 1, 11),
        "Priprema liste clanova"
    );

    CheckDelete(
        group.DeleteMember("A", 1, "C", info, notify)
        == DeleteResult::OK &&
        group.FindMember("C") == nullptr &&
        group.GetMemberCount() == 3,
        "Brisanje cvora iz sredine liste"
    );

    CheckDelete(
        group.DeleteMember("A", 1, "D", info, notify)
        == DeleteResult::OK &&
        group.GetMemberCount() == 2,
        "Brisanje prvog cvora liste"
    );

    CheckDelete(
        group.DeleteMember("A", 1, "B", info, notify)
        == DeleteResult::OK &&
        group.GetMemberCount() == 1,
        "Brisanje pretposlednjeg clana"
    );

    CheckDelete(
        group.DeleteMember("A", 1, "A", info, notify)
        == DeleteResult::OK &&
        group.GetMemberCount() == 0,
        "Brisanje poslednjeg clana"
    );

    CheckDelete(
        group.AddPendingMember("Novi") &&
        group.FindMember("Novi") != nullptr &&
        group.GetMemberCount() == 1,
        "Grupa ostaje upotrebljiva nakon sto postane prazna"
    );
}

int RunDeleteTests() {
    deleteFailed = 0;

    std::printf("\n--- DELETE TESTOVI ---\n");

    TestDeleteConnectedAndSelf();
    TestPendingAndInvalidRequests();
    TestListPositionsAndReuse();

    std::printf(
        "Neuspesnih Delete testova: %d\n",
        deleteFailed
    );

    return deleteFailed;
}
