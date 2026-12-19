
#include "OperationProcessor.h"

#include <cstdio>
#include <cstring>

namespace
{
    int processorFailed = 0;

    void CheckProcessor(bool condition, const char* name)
    {
        std::printf("[%s] %s\n",
            condition ? "PASS" : "FAIL", name);

        if (!condition)
            ++processorFailed;
    }

    bool Execute(
        ServerCore::OperationProcessor& processor,
        ServerCore::ConnectionSession& session,
        Protocol::MessageType operation,
        std::uint32_t requestId,
        const std::uint8_t* payload,
        std::size_t payloadLength,
        ServerCore::OperationOutcome& outcome)
    {
        std::uint8_t frame[
            Protocol::MAX_MESSAGE_SIZE]{};

            std::size_t written = 0;

            if (!Protocol::BuildFrame(
                operation,
                requestId,
                payload,
                payloadLength,
                frame,
                sizeof(frame),
                written))
            {
                return false;
            }

            return processor.ProcessFrame(
                session, frame, written, outcome);
    }

    bool HasStatus(
        const ServerCore::OperationOutcome& outcome,
        Protocol::MessageType expectedOperation,
        Protocol::Status expectedStatus,
        std::uint32_t expectedRequestId)
    {
        Protocol::Header header{};
        const std::uint8_t* payload = nullptr;
        std::size_t consumed = 0;

        if (Protocol::ReadFrame(
            outcome.responseFrame,
            outcome.responseLength,
            header,
            payload,
            consumed)
            != Protocol::FrameResult::COMPLETE ||
            consumed != outcome.responseLength ||
            header.type != Protocol::MessageType::RESPONSE ||
            header.requestId != expectedRequestId)
        {
            return false;
        }

        Protocol::Reader reader(
            payload, header.payloadLength);

        std::uint16_t operation = 0;
        std::uint16_t status = 0;

        return reader.GetU16(operation) &&
            reader.GetU16(status) &&
            operation ==
            static_cast<std::uint16_t>(
                expectedOperation) &&
            status ==
            static_cast<std::uint16_t>(
                expectedStatus) &&
            outcome.status == expectedStatus;
    }

    bool ReadNotification(
        const ServerCore::OperationOutcome& outcome,
        std::uint16_t expectedCount,
        std::uint32_t firstTerm,
        std::uint32_t secondTerm)
    {
        if (!outcome.hasNotification)
            return false;

        Protocol::Header header{};
        const std::uint8_t* payload = nullptr;
        std::size_t consumed = 0;

        if (Protocol::ReadFrame(
            outcome.notificationFrame,
            outcome.notificationLength,
            header,
            payload,
            consumed)
            != Protocol::FrameResult::COMPLETE ||
            header.type !=
            Protocol::MessageType::CONSENSUS_NOTIFY ||
            header.requestId != 0)
        {
            return false;
        }

        Protocol::Reader reader(
            payload, header.payloadLength);

        std::uint32_t terms[Protocol::MAX_TERMS]{};
        std::uint16_t count = 0;

        if (!reader.GetTerms(
            terms, Protocol::MAX_TERMS, count) ||
            !reader.AtEnd() ||
            count != expectedCount)
        {
            return false;
        }

        if (count >= 1 && terms[0] != firstTerm)
            return false;

        if (count >= 2 && terms[1] != secondTerm)
            return false;

        return true;
    }

    bool MakeConnectPayload(
        std::uint8_t* buffer,
        std::size_t capacity,
        const char* group,
        const char* name,
        std::size_t& size)
    {
        Protocol::Writer writer(buffer, capacity);

        if (!writer.PutName(group) ||
            !writer.PutName(name))
        {
            return false;
        }

        size = writer.Size();
        return true;
    }

    bool MakeNamePayload(
        std::uint8_t* buffer,
        std::size_t capacity,
        const char* name,
        std::size_t& size)
    {
        Protocol::Writer writer(buffer, capacity);

        if (!writer.PutName(name))
            return false;

        size = writer.Size();
        return true;
    }

    bool MakeTermsPayload(
        std::uint8_t* buffer,
        std::size_t capacity,
        const std::uint32_t* terms,
        std::uint16_t count,
        std::size_t& size)
    {
        Protocol::Writer writer(buffer, capacity);

        if (!writer.PutTerms(count, terms))
            return false;

        size = writer.Size();
        return true;
    }
}

int RunOperationProcessorTests()
{
    using namespace ServerCore;
    using namespace Protocol;

    processorFailed = 0;

    std::printf(
        "\n--- OPERATION PROCESSOR (OZ) TESTOVI ---\n");

    OperationProcessor processor(10);

    CheckProcessor(
        processor.IsValid(),
        "OZ uspesno inicijalizovan");

    ConnectionSession ana(11, 111);
    ConnectionSession marko(22, 222);
    ConnectionSession nepoznat(33, 333);

    OperationOutcome outcome{};

    std::uint8_t payload[256]{};
    std::size_t length = 0;

    // Bez CONNECT nema drugih operacija.
    bool ok = Execute(
        processor, nepoznat,
        MessageType::GET_BEST_TERMS,
        1, nullptr, 0, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::GET_BEST_TERMS,
            Status::NOT_IN_GROUP, 1),
        "Nepovezan klijent nema pravo upita");

    // Prvi CONNECT kreira grupu.
    bool prepared = MakeConnectPayload(
        payload, sizeof(payload),
        "Dispeceri", "Ana", length);

    ok = prepared && Execute(
        processor, ana,
        MessageType::CONNECT,
        2, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::CONNECT,
            Status::OK, 2) &&
        ana.IsConnected(),
        "Prvi CONNECT kreira grupu i povezuje Anu");

    CheckProcessor(
        processor.GetGroupCount() == 1,
        "Registar sadrzi jednu grupu");

    // Pre glasanja najbolji termini ne postoje.
    ok = Execute(
        processor, ana,
        MessageType::GET_BEST_TERMS,
        3, nullptr, 0, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::GET_BEST_TERMS,
            Status::OK, 3),
        "GET_BEST_TERMS bez glasova je uspesan");

    // Nepoznat clan ne moze sam u postojecu grupu.
    prepared = MakeConnectPayload(
        payload, sizeof(payload),
        "Dispeceri", "Marko", length);

    ok = prepared && Execute(
        processor, marko,
        MessageType::CONNECT,
        4, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::CONNECT,
            Status::NOT_IN_GROUP, 4),
        "Nepoznat clan odbijen pre ADD");

    // Ana dodaje Marka kao PENDING.
    prepared = MakeNamePayload(
        payload, sizeof(payload),
        "Marko", length);

    ok = prepared && Execute(
        processor, ana,
        MessageType::ADD,
        5, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::ADD,
            Status::OK, 5),
        "Ana dodaje Marka");

    // Nepovezan klijent ne moze dodavati clanove.
    ok = Execute(
        processor, nepoznat,
        MessageType::ADD,
        6, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::ADD,
            Status::NOT_IN_GROUP, 6),
        "Nepovezan klijent ne moze koristiti ADD");

    // Marko se sada povezuje.
    prepared = MakeConnectPayload(
        payload, sizeof(payload),
        "Dispeceri", "Marko", length);

    ok = prepared && Execute(
        processor, marko,
        MessageType::CONNECT,
        7, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::CONNECT,
            Status::OK, 7) &&
        marko.IsConnected(),
        "Pending Marko uspesno povezan");

    // Dupla konekcija istog klijenta.
    ok = Execute(
        processor, marko,
        MessageType::CONNECT,
        8, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::CONNECT,
            Status::ALREADY_EXISTS, 8),
        "Dupla konekcija odbijena");

    // Ana glasa: duplikat termina 5.
    std::uint32_t anaTerms[] = { 2, 5, 5, 7 };

    prepared = MakeTermsPayload(
        payload, sizeof(payload),
        anaTerms, 4, length);

    ok = prepared && Execute(
        processor, ana,
        MessageType::SEND_TERMS,
        9, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::SEND_TERMS,
            Status::OK, 9) &&
        !outcome.hasNotification,
        "Ana glasa bez konsenzusa");

    // Marko glasa za 5 i 7.
    std::uint32_t markoTerms[] = { 5, 7 };

    prepared = MakeTermsPayload(
        payload, sizeof(payload),
        markoTerms, 2, length);

    ok = prepared && Execute(
        processor, marko,
        MessageType::SEND_TERMS,
        10, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::SEND_TERMS,
            Status::OK, 10),
        "Marko uspesno glasa");

    CheckProcessor(
        ok && ReadNotification(
            outcome, 2, 5, 7) &&
        std::strcmp(
            outcome.notificationGroup,
            "Dispeceri") == 0,
        "Konsenzus 5 i 7 priprema NOTIFY");

    // Ponovljeni izbori ne prave novi NOTIFY.
    ok = Execute(
        processor, marko,
        MessageType::SEND_TERMS,
        11, payload, length, outcome);

    CheckProcessor(
        ok && !outcome.hasNotification,
        "Isti izbori ne dupliraju notifikacije");

    // GET_BEST_TERMS vraca 5 i 7 sa 2 glasa.
    ok = Execute(
        processor, ana,
        MessageType::GET_BEST_TERMS,
        12, nullptr, 0, outcome);

    bool bestCorrect = false;

    if (ok && HasStatus(
        outcome, MessageType::GET_BEST_TERMS,
        Status::OK, 12))
    {
        Header header{};
        const std::uint8_t* data = nullptr;
        std::size_t used = 0;

        if (ReadFrame(
            outcome.responseFrame,
            outcome.responseLength,
            header, data, used) ==
            FrameResult::COMPLETE)
        {
            Reader reader(data, header.payloadLength);

            std::uint16_t op = 0, status = 0, count = 0;
            std::uint32_t maxVotes = 0;
            std::uint32_t terms[1000]{};

            bestCorrect =
                reader.GetU16(op) &&
                reader.GetU16(status) &&
                reader.GetU32(maxVotes) &&
                reader.GetTerms(terms, 1000, count) &&
                reader.AtEnd() &&
                maxVotes == 2 &&
                count == 2 &&
                terms[0] == 5 &&
                terms[1] == 7;
        }
    }

    CheckProcessor(
        bestCorrect,
        "GET_BEST_TERMS vraca 5 i 7 sa dva glasa");

    // ID 10 nije dozvoljen za grupu sa 10 termina.
    std::uint32_t invalidTerm[] = { 10 };

    prepared = MakeTermsPayload(
        payload, sizeof(payload),
        invalidTerm, 1, length);

    ok = prepared && Execute(
        processor, ana,
        MessageType::SEND_TERMS,
        13, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::SEND_TERMS,
            Status::INVALID_TERM, 13) &&
        !outcome.hasNotification,
        "Termin van granice grupe odbijen");

    // DELETE uklanja Marka i vraca njegovu sesiju.
    prepared = MakeNamePayload(
        payload, sizeof(payload),
        "Marko", length);

    ok = prepared && Execute(
        processor, ana,
        MessageType::DELETE_MEMBER,
        14, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::DELETE_MEMBER,
            Status::OK, 14) &&
        outcome.deletedWasConnected &&
        outcome.deletedSessionId == 22 &&
        outcome.deletedSocketHandle == 222,
        "DELETE vraca podatke Markove sesije");

    CheckProcessor(
        outcome.hasNotification &&
        ReadNotification(outcome, 3, 2, 5),
        "Brisanje Marka menja neprazan konsenzus");

    // Markov stari identitet vise nije validan.
    ok = Execute(
        processor, marko,
        MessageType::GET_BEST_TERMS,
        15, nullptr, 0, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::GET_BEST_TERMS,
            Status::NOT_IN_GROUP, 15),
        "Obrisana sesija nema pristup grupi");

    // Ana moze obrisati samu sebe.
    prepared = MakeNamePayload(
        payload, sizeof(payload),
        "Ana", length);

    ok = prepared && Execute(
        processor, ana,
        MessageType::DELETE_MEMBER,
        16, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::DELETE_MEMBER,
            Status::OK, 16) &&
        !ana.IsConnected() &&
        !outcome.hasNotification,
        "Samobrisanje ne zatvara TCP sesiju");

    // Ista konekcija sada moze u drugu grupu.
    prepared = MakeConnectPayload(
        payload, sizeof(payload),
        "DrugaGrupa", "Ana", length);

    ok = prepared && Execute(
        processor, ana,
        MessageType::CONNECT,
        17, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::CONNECT,
            Status::OK, 17) &&
        processor.GetGroupCount() == 2,
        "Posle samobrisanja moguc novi CONNECT");

    // Prekid veze ne brise clanstvo.
    CheckProcessor(
        processor.Disconnect(ana) &&
        !ana.IsConnected(),
        "Disconnect odjavljuje clana bez brisanja");

    // Novo TCP povezivanje istog clana.
    ConnectionSession anaPonovo(44, 444);

    ok = Execute(
        processor, anaPonovo,
        MessageType::CONNECT,
        18, payload, length, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::CONNECT,
            Status::OK, 18) &&
        anaPonovo.IsConnected(),
        "Ponovno povezivanje nakon Disconnect");

    // Prazan ADD payload je nevalidan.
    ok = Execute(
        processor, anaPonovo,
        MessageType::ADD,
        19, nullptr, 0, outcome);

    CheckProcessor(
        ok && HasStatus(
            outcome, MessageType::ADD,
            Status::INVALID_REQUEST, 19),
        "Nevalidan ADD daje INVALID_REQUEST");

    CheckProcessor(
        processor.GetGroupCount() == 2,
        "Nevalidni zahtevi ne kreiraju grupe");

    std::printf(
        "Neuspesnih OperationProcessor testova: %d\n",
        processorFailed);

    return processorFailed;
}
