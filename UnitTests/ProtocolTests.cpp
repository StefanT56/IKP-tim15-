
#include "Protocol.h"

#include <cstdio>
#include <cstring>
#include <cstdint>

static int protocolFailed = 0;

static void CheckProtocol(
    bool value,
    const char* name)
{
    std::printf(
        "[%s] %s\n",
        value ? "PASS" : "FAIL",
        name
    );

    if (!value)
        ++protocolFailed;
}

int RunProtocolTests()
{
    using namespace Protocol;

    protocolFailed = 0;

    std::printf("\n--- PROTOCOL TESTOVI ---\n");

    std::uint8_t payload[4096] = {};
    Writer writer(payload, sizeof(payload));

    // Test 1: CONNECT payload
    CheckProtocol(
        writer.PutName("Dispeceri") &&
        writer.PutName("Ana"),
        "CONNECT payload sa dva imena"
    );

    std::uint8_t frame[MAX_MESSAGE_SIZE] = {};
    std::size_t size = 0;

    CheckProtocol(
        BuildFrame(
            MessageType::CONNECT,
            42,
            payload,
            writer.Size(),
            frame,
            sizeof(frame),
            size),
        "CONNECT frame kreiran"
    );

    // Test 2: Big endian zaglavlje
    CheckProtocol(
        frame[0] == 0 &&
        frame[1] == 1 &&
        frame[2] == 0 &&
        frame[3] == 1 &&
        frame[8] == 0 &&
        frame[9] == 0 &&
        frame[10] == 0 &&
        frame[11] == 42,
        "Big endian zaglavlje"
    );

    // Test 3: Citanje frejma
    Header header{};
    const std::uint8_t* body = nullptr;
    std::size_t consumed = 0;

    CheckProtocol(
        ReadFrame(
            frame, size, header, body, consumed
        ) == FrameResult::COMPLETE &&
        header.requestId == 42 &&
        header.version == 1 &&
        header.payloadLength == writer.Size() &&
        consumed == size,
        "Dekodiranje kompletnog frejma"
    );

    Reader reader(body, header.payloadLength);

    char group[65] = {};
    char name[65] = {};

    CheckProtocol(
        reader.GetName(group, sizeof(group)) &&
        reader.GetName(name, sizeof(name)) &&
        reader.AtEnd() &&
        std::strcmp(group, "Dispeceri") == 0 &&
        std::strcmp(name, "Ana") == 0,
        "Dekodiranje imena"
    );

    // Test 4: Nepotpune TCP poruke
    CheckProtocol(
        ReadFrame(
            frame, 5, header, body, consumed
        ) == FrameResult::INCOMPLETE &&
        consumed == 0,
        "Delimicno zaglavlje"
    );

    CheckProtocol(
        ReadFrame(
            frame, size - 1, header, body, consumed
        ) == FrameResult::INCOMPLETE &&
        consumed == 0,
        "Delimicni payload"
    );

    // Test 5: Prazan GET_BEST_TERMS zahtev
    std::uint8_t second[HEADER_SIZE] = {};
    std::size_t secondSize = 0;

    CheckProtocol(
        BuildFrame(
            MessageType::GET_BEST_TERMS,
            43,
            nullptr,
            0,
            second,
            sizeof(second),
            secondSize
        ) &&
        secondSize == HEADER_SIZE,
        "Prazan GET_BEST_TERMS payload"
    );

    // Test 6: Dve poruke u jednom TCP baferu
    std::uint8_t merged[128] = {};

    std::memcpy(merged, frame, size);
    std::memcpy(
        merged + size, second, secondSize
    );

    CheckProtocol(
        ReadFrame(
            merged,
            size + secondSize,
            header,
            body,
            consumed
        ) == FrameResult::COMPLETE &&
        consumed == size &&
        header.requestId == 42,
        "Dve poruke u jednom TCP baferu"
    );

    CheckProtocol(
        ReadFrame(
            merged + consumed,
            secondSize,
            header,
            body,
            consumed
        ) == FrameResult::COMPLETE &&
        consumed == secondSize &&
        header.type == MessageType::GET_BEST_TERMS,
        "Izdvajanje druge poruke"
    );

    // Test 7: Lista od 1000 termina
    std::uint32_t ids[1000] = {};

    for (std::size_t i = 0; i < 1000; ++i)
        ids[i] = static_cast<std::uint32_t>(i);

    Writer full(payload, sizeof(payload));

    CheckProtocol(
        full.PutTerms(1000, ids) &&
        full.Size() == 4002,
        "Lista od 1000 termina"
    );

    CheckProtocol(
        BuildFrame(
            MessageType::SEND_TERMS,
            99,
            payload,
            full.Size(),
            frame,
            sizeof(frame),
            size
        ) &&
        size == 4014,
        "Najveci SEND_TERMS okvir staje u 4096"
    );

    CheckProtocol(
        ReadFrame(
            frame, size, header, body, consumed
        ) == FrameResult::COMPLETE,
        "Citanje liste iz frejma"
    );

    Reader fullReader(
        body, header.payloadLength
    );

    std::uint32_t decoded[1000] = {};
    std::uint16_t count = 0;

    CheckProtocol(
        fullReader.GetTerms(decoded, 1000, count) &&
        count == 1000 &&
        decoded[0] == 0 &&
        decoded[999] == 999 &&
        fullReader.AtEnd(),
        "Dekodiranje liste od 1000 termina"
    );

    // Test 8: Nedovoljan izlazni kapacitet
    Reader smallReader(
        body, header.payloadLength
    );

    CheckProtocol(
        !smallReader.GetTerms(decoded, 999, count) &&
        smallReader.Remaining() == 4002,
        "Premali izlazni bafer odbijen bez pomeranja"
    );

    // Test 9: Nevalidne poruke
    CheckProtocol(
        !BuildFrame(
            MessageType::SEND_TERMS,
            1, payload, 4085,
            frame, sizeof(frame), size),
        "Poruka preko 4096 odbijena"
    );

    CheckProtocol(
        !BuildFrame(
            MessageType::CONNECT,
            0, payload, 1,
            frame, sizeof(frame), size),
        "Nulti requestId zahteva odbijen"
    );

    CheckProtocol(
        BuildFrame(
            MessageType::CONSENSUS_NOTIFY,
            0, payload, 2,
            frame, sizeof(frame), size),
        "Notifikacija ima requestId 0"
    );

    CheckProtocol(
        !BuildFrame(
            MessageType::CONSENSUS_NOTIFY,
            5, payload, 2,
            frame, sizeof(frame), size),
        "Notifikacija sa ID razlicitim od 0 odbijena"
    );

    CheckProtocol(
        !BuildFrame(
            MessageType::GET_BEST_TERMS,
            5, payload, 2,
            frame, sizeof(frame), size),
        "GET_BEST_TERMS sa payload-om odbijen"
    );

    // Test 10: Nevalidna zaglavlja
    std::uint8_t bad[HEADER_SIZE] = {};

    CheckProtocol(
        EncodeHeader(
            Header{ MessageType::ADD, 1, 0, 5 },
            bad,
            sizeof(bad)),
        "Validno ADD zaglavlje"
    );

    bad[2] = 0;
    bad[3] = 2;

    CheckProtocol(
        ReadFrame(
            bad, sizeof(bad),
            header, body, consumed
        ) == FrameResult::INVALID,
        "Pogresna verzija odbijena"
    );

    bad[2] = 0;
    bad[3] = 1;
    bad[0] = 0;
    bad[1] = 99;

    CheckProtocol(
        ReadFrame(
            bad, sizeof(bad),
            header, body, consumed
        ) == FrameResult::INVALID,
        "Nepoznat tip poruke odbijen"
    );

    bad[0] = 0;
    bad[1] = 4;
    bad[4] = 0;
    bad[5] = 0;
    bad[6] = 0x10;
    bad[7] = 0;

    CheckProtocol(
        ReadFrame(
            bad, sizeof(bad),
            header, body, consumed
        ) == FrameResult::INVALID,
        "Prevelika duzina payload-a odbijena"
    );

    // Test 11: Nevalidan UTF-8
    std::uint8_t badName[] = {
        0, 2, 0xC0, 0xAF
    };

    Reader malformed(
        badName, sizeof(badName)
    );

    char output[65] = {};

    CheckProtocol(
        !malformed.GetName(output, sizeof(output)) &&
        malformed.Remaining() == 4,
        "Nevalidan UTF8 odbijen"
    );

    // Test 12: Premali bafer za ime
    std::uint8_t one[] = { 0, 1, 'A' };
    Reader proper(one, sizeof(one));

    CheckProtocol(
        !proper.GetName(output, 1) &&
        proper.Remaining() == 3,
        "Premali string bafer odbijen"
    );

    // Test 13: U16 i U32
    std::uint8_t values[16] = {};
    Writer numeric(values, sizeof(values));

    CheckProtocol(
        numeric.PutU16(0xABCD) &&
        numeric.PutU32(0x12345678) &&
        values[0] == 0xAB &&
        values[1] == 0xCD &&
        values[2] == 0x12 &&
        values[5] == 0x78,
        "U16 i U32 big endian"
    );

    Reader numbers(
        values, numeric.Size()
    );

    std::uint16_t n16 = 0;
    std::uint32_t n32 = 0;

    CheckProtocol(
        numbers.GetU16(n16) &&
        numbers.GetU32(n32) &&
        numbers.AtEnd() &&
        n16 == 0xABCD &&
        n32 == 0x12345678,
        "Citanje U16 i U32"
    );

    std::printf(
        "Neuspesnih Protocol testova: %d\n",
        protocolFailed
    );

    return protocolFailed;
}
