
#include "OperationCodec.h"
#include "Protocol.h"

#include <cstdio>
#include <cstring>
#include <cstdint>

namespace
{
    int failures = 0;

    void Check(bool ok, const char* text)
    {
        std::printf("[%s] %s\n",
            ok ? "PASS" : "FAIL", text);

        if (!ok)
            ++failures;
    }

    bool MakeRequest(
        Protocol::MessageType type,
        std::uint32_t id,
        const std::uint8_t* payload,
        std::size_t payloadLength,
        std::uint8_t* frame,
        std::size_t& frameLength)
    {
        return Protocol::BuildFrame(
            type, id, payload, payloadLength,
            frame, Protocol::MAX_MESSAGE_SIZE,
            frameLength);
    }
}

int RunOperationCodecTests()
{
    using namespace OperationCodec;
    using namespace Protocol;

    failures = 0;

    std::printf(
        "\n--- OPERATION CODEC TESTOVI ---\n");

    std::uint8_t payload[MAX_PAYLOAD_SIZE]{};
    std::uint8_t frame[MAX_MESSAGE_SIZE]{};

    std::size_t frameLength = 0;
    Request request{};

    // Test 1: CONNECT
    Writer connectPayload(payload, sizeof(payload));

    bool connectPrepared =
        connectPayload.PutName("Dispeceri") &&
        connectPayload.PutName("Ana") &&
        MakeRequest(
            MessageType::CONNECT, 1,
            payload, connectPayload.Size(),
            frame, frameLength);

    Check(connectPrepared,
        "CONNECT poruka formirana");

    Check(
        connectPrepared &&
        DecodeRequest(
            frame, frameLength, request)
        == DecodeResult::OK &&
        request.operation == MessageType::CONNECT &&
        request.requestId == 1 &&
        std::strcmp(
            request.groupName, "Dispeceri") == 0 &&
        std::strcmp(
            request.processName, "Ana") == 0,
        "CONNECT dekodira grupu i clana");

    // Test 2: ADD
    Writer addPayload(payload, sizeof(payload));

    bool addPrepared =
        addPayload.PutName("Marko") &&
        MakeRequest(
            MessageType::ADD, 2,
            payload, addPayload.Size(),
            frame, frameLength);

    Check(
        addPrepared &&
        DecodeRequest(
            frame, frameLength, request)
        == DecodeResult::OK &&
        std::strcmp(
            request.targetName, "Marko") == 0,
        "ADD dekodira ime novog clana");

    // Test 3: DELETE
    Writer deletePayload(payload, sizeof(payload));

    bool deletePrepared =
        deletePayload.PutName("Petar") &&
        MakeRequest(
            MessageType::DELETE_MEMBER, 3,
            payload, deletePayload.Size(),
            frame, frameLength);

    Check(
        deletePrepared &&
        DecodeRequest(
            frame, frameLength, request)
        == DecodeResult::OK &&
        std::strcmp(
            request.targetName, "Petar") == 0,
        "DELETE dekodira ime clana");

    // Test 4: GET_BEST_TERMS
    bool bestPrepared =
        MakeRequest(
            MessageType::GET_BEST_TERMS, 4,
            nullptr, 0, frame, frameLength);

    Check(
        bestPrepared &&
        DecodeRequest(
            frame, frameLength, request)
        == DecodeResult::OK &&
        request.termCount == 0,
        "GET_BEST_TERMS prihvata prazan payload");

    // Test 5: SEND_TERMS
    std::uint32_t sentTerms[] = { 2, 5, 5, 7 };

    Writer termsPayload(payload, sizeof(payload));

    bool sendPrepared =
        termsPayload.PutTerms(4, sentTerms) &&
        MakeRequest(
            MessageType::SEND_TERMS, 5,
            payload, termsPayload.Size(),
            frame, frameLength);

    Check(
        sendPrepared &&
        DecodeRequest(
            frame, frameLength, request)
        == DecodeResult::OK &&
        request.termCount == 4 &&
        request.terms[0] == 2 &&
        request.terms[1] == 5 &&
        request.terms[2] == 5 &&
        request.terms[3] == 7,
        "SEND_TERMS dekodira listu bez promene podataka");

    // Test 6: Nepotpuna TCP poruka
    Check(
        DecodeRequest(
            frame, frameLength - 1, request)
        == DecodeResult::INVALID_REQUEST,
        "Odbija nepotpun okvir");

    // Test 7: Visak bajtova
    std::uint8_t extra[MAX_MESSAGE_SIZE + 1]{};

    std::memcpy(extra, frame, frameLength);
    extra[frameLength] = 42;

    Check(
        DecodeRequest(
            extra, frameLength + 1, request)
        == DecodeResult::INVALID_REQUEST,
        "Odbija visak bajtova posle okvira");

    // Test 8: Nevalidan ID termina
    std::uint32_t invalidTerm[] = { 1000 };

    Writer badTerms(payload, sizeof(payload));

    bool badReady =
        badTerms.PutTerms(1, invalidTerm) &&
        MakeRequest(
            MessageType::SEND_TERMS, 6,
            payload, badTerms.Size(),
            frame, frameLength);

    Check(
        badReady &&
        DecodeRequest(
            frame, frameLength, request)
        == DecodeResult::INVALID_TERM,
        "Odbija termin 1000 kao INVALID_TERM");

    // Test 9: Skracena lista
    std::uint8_t badCountPayload[] = {
        0, 2, 0, 0, 0, 5
    };

    bool countReady =
        MakeRequest(
            MessageType::SEND_TERMS, 7,
            badCountPayload,
            sizeof(badCountPayload),
            frame, frameLength);

    Check(
        countReady &&
        DecodeRequest(
            frame, frameLength, request)
        == DecodeResult::INVALID_REQUEST,
        "Odbija skracenu listu termina");

    // Test 10: Nepoznata dodatna polja
    std::uint8_t extraPayload[] = {
        0, 1, 'A', 99
    };

    bool malformedAdd =
        MakeRequest(
            MessageType::ADD, 8,
            extraPayload, sizeof(extraPayload),
            frame, frameLength);

    Check(
        malformedAdd &&
        DecodeRequest(
            frame, frameLength, request)
        == DecodeResult::INVALID_REQUEST,
        "ADD ne prihvata dodatne bajtove u payload-u");

    // Test 11: CONNECT RESPONSE
    Response response{};

    response.operation = MessageType::CONNECT;
    response.status = Status::OK;
    response.memberStatus = MEMBER_CONNECTED;
    response.termCount = 2;
    response.terms[0] = 5;
    response.terms[1] = 7;

    std::size_t written = 0;

    bool replyReady =
        BuildResponse(
            10, response,
            frame, sizeof(frame), written);

    Check(replyReady,
        "CONNECT odgovor formiran");

    Header h{};
    const std::uint8_t* p = nullptr;
    std::size_t used = 0;

    std::uint16_t op = 0;
    std::uint16_t st = 0;
    std::uint16_t member = 0;
    std::uint16_t n = 0;

    std::uint32_t responseTerms[1000]{};

    bool replyHeaderOk =
        replyReady &&
        ReadFrame(
            frame, written, h, p, used)
        == FrameResult::COMPLETE;

    Reader connectReader(
        p, replyHeaderOk ? h.payloadLength : 0);

    Check(
        replyHeaderOk &&
        h.requestId == 10 &&
        h.type == MessageType::RESPONSE &&
        connectReader.GetU16(op) &&
        connectReader.GetU16(st) &&
        connectReader.GetU16(member) &&
        connectReader.GetTerms(
            responseTerms, 1000, n) &&
        connectReader.AtEnd() &&
        op == 1 && st == 0 &&
        member == MEMBER_CONNECTED &&
        n == 2 &&
        responseTerms[0] == 5 &&
        responseTerms[1] == 7,
        "CONNECT odgovor sadrzi status i konsenzus");

    // Test 12: ADD RESPONSE
    response = Response{};

    response.operation = MessageType::ADD;
    response.status = Status::OK;
    response.memberStatus = MEMBER_PENDING;

    replyReady = BuildResponse(
        11, response,
        frame, sizeof(frame), written);

    replyHeaderOk =
        replyReady &&
        ReadFrame(
            frame, written, h, p, used)
        == FrameResult::COMPLETE;

    Reader addReader(
        p, replyHeaderOk ? h.payloadLength : 0);

    std::uint16_t dataField = 9;

    Check(
        replyHeaderOk &&
        addReader.GetU16(op) &&
        addReader.GetU16(st) &&
        addReader.GetU16(dataField) &&
        addReader.AtEnd() &&
        op == 4 && st == 0 &&
        dataField == MEMBER_PENDING,
        "ADD odgovor sadrzi PENDING status");

    // Test 13: SEND_TERMS RESPONSE
    response = Response{};

    response.operation = MessageType::SEND_TERMS;
    response.status = Status::OK;
    response.acceptedUniqueCount = 3;

    replyReady = BuildResponse(
        12, response,
        frame, sizeof(frame), written);

    replyHeaderOk =
        replyReady &&
        ReadFrame(
            frame, written, h, p, used)
        == FrameResult::COMPLETE;

    Reader sendReader(
        p, replyHeaderOk ? h.payloadLength : 0);

    Check(
        replyHeaderOk &&
        sendReader.GetU16(op) &&
        sendReader.GetU16(st) &&
        sendReader.GetU16(dataField) &&
        sendReader.AtEnd() &&
        op == 2 && st == 0 &&
        dataField == 3,
        "SEND_TERMS odgovor vraca broj jedinstvenih termina");

    // Test 14: GET_BEST_TERMS RESPONSE
    response = Response{};

    response.operation = MessageType::GET_BEST_TERMS;
    response.status = Status::OK;
    response.maxVotes = 3;
    response.termCount = 2;
    response.terms[0] = 5;
    response.terms[1] = 7;

    replyReady = BuildResponse(
        13, response,
        frame, sizeof(frame), written);

    replyHeaderOk =
        replyReady &&
        ReadFrame(
            frame, written, h, p, used)
        == FrameResult::COMPLETE;

    Reader bestReader(
        p, replyHeaderOk ? h.payloadLength : 0);

    std::uint32_t maxVotes = 0;

    Check(
        replyHeaderOk &&
        bestReader.GetU16(op) &&
        bestReader.GetU16(st) &&
        bestReader.GetU32(maxVotes) &&
        bestReader.GetTerms(
            responseTerms, 1000, n) &&
        bestReader.AtEnd() &&
        op == 3 && st == 0 &&
        maxVotes == 3 && n == 2 &&
        responseTerms[0] == 5 &&
        responseTerms[1] == 7,
        "GET_BEST_TERMS odgovor sadrzi maksimum i listu");

    // Test 15: DELETE RESPONSE
    response = Response{};

    response.operation = MessageType::DELETE_MEMBER;
    response.status = Status::OK;

    replyReady = BuildResponse(
        14, response,
        frame, sizeof(frame), written);

    replyHeaderOk =
        replyReady &&
        ReadFrame(
            frame, written, h, p, used)
        == FrameResult::COMPLETE;

    Reader deleteReader(
        p, replyHeaderOk ? h.payloadLength : 0);

    Check(
        replyHeaderOk &&
        deleteReader.GetU16(op) &&
        deleteReader.GetU16(st) &&
        deleteReader.AtEnd() &&
        op == 5 && st == 0,
        "DELETE odgovor sadrzi operation i status");

    // Test 16: Odgovor sa greskom
    response = Response{};

    response.operation = MessageType::SEND_TERMS;
    response.status = Status::INVALID_TERM;
    response.acceptedUniqueCount = 500;

    replyReady = BuildResponse(
        15, response,
        frame, sizeof(frame), written);

    replyHeaderOk =
        replyReady &&
        ReadFrame(
            frame, written, h, p, used)
        == FrameResult::COMPLETE;

    Reader errorReader(
        p, replyHeaderOk ? h.payloadLength : 0);

    Check(
        replyHeaderOk &&
        h.payloadLength == 4 &&
        errorReader.GetU16(op) &&
        errorReader.GetU16(st) &&
        errorReader.AtEnd() &&
        op == 2 && st == 5,
        "Greska sadrzi samo operation i status");

    // Test 17: CONSENSUS_NOTIFY
    std::uint32_t consensus[] = { 5, 7 };

    bool notifyReady =
        BuildConsensusNotify(
            2, consensus,
            frame, sizeof(frame), written);

    bool notifyHeaderOk =
        notifyReady &&
        ReadFrame(
            frame, written, h, p, used)
        == FrameResult::COMPLETE;

    Reader notificationReader(
        p, notifyHeaderOk ? h.payloadLength : 0);

    Check(
        notifyHeaderOk &&
        h.type == MessageType::CONSENSUS_NOTIFY &&
        h.requestId == 0 &&
        notificationReader.GetTerms(
            responseTerms, 1000, n) &&
        notificationReader.AtEnd() &&
        n == 2 &&
        responseTerms[0] == 5 &&
        responseTerms[1] == 7,
        "CONSENSUS_NOTIFY sadrzi ispravnu listu");

    // Test 18: Prazan konsenzus
    Check(
        !BuildConsensusNotify(
            0, nullptr,
            frame, sizeof(frame), written),
        "Prazan konsenzus ne salje notifikaciju");

    // Test 19: Najveca dozvoljena lista
    response = Response{};

    response.operation = MessageType::GET_BEST_TERMS;
    response.status = Status::OK;
    response.maxVotes = 10;
    response.termCount = 1000;

    for (std::uint32_t i = 0; i < 1000; ++i)
        response.terms[i] = i;

    Check(
        BuildResponse(
            16, response,
            frame, sizeof(frame), written) &&
        written == 4022,
        "GET_BEST_TERMS sa 1000 termina staje u 4096");

    // Test 20: Premali izlazni bafer
    Check(
        !BuildResponse(
            16, response,
            frame, 100, written) &&
        written == 0,
        "Premali bafer za RESPONSE odbijen");

    // Test 21: Nevalidan requestId
    Check(
        !BuildResponse(
            0, response,
            frame, sizeof(frame), written) &&
        written == 0,
        "RESPONSE sa requestId=0 odbijen");

    std::printf(
        "Neuspesnih OperationCodec testova: %d\n",
        failures);

    return failures;
}
