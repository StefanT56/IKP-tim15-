
#pragma once

#include <cstddef>
#include <cstdint>

namespace Protocol
{
    constexpr std::size_t HEADER_SIZE = 12;
    constexpr std::size_t MAX_MESSAGE_SIZE = 4096;
    constexpr std::size_t MAX_PAYLOAD_SIZE =
        MAX_MESSAGE_SIZE - HEADER_SIZE;

    constexpr std::size_t MAX_NAME_BYTES = 64;
    constexpr std::size_t MAX_TERMS = 1000;
    constexpr std::uint16_t VERSION = 1;

    // Vrste poruka prema prihvacenom dizajnu.
    enum class MessageType : std::uint16_t
    {
        CONNECT = 1,
        SEND_TERMS = 2,
        GET_BEST_TERMS = 3,
        ADD = 4,
        DELETE_MEMBER = 5,
        RESPONSE = 100,
        CONSENSUS_NOTIFY = 101
    };

    // Status u RESPONSE poruci.
    enum class Status : std::uint16_t
    {
        OK = 0,
        INVALID_REQUEST = 1,
        NOT_IN_GROUP = 2,
        NOT_FOUND = 3,
        ALREADY_EXISTS = 4,
        INVALID_TERM = 5,
        BUSY = 6,
        INTERNAL_ERROR = 7
    };

    // Logicki prikaz zaglavlja od 12 bajtova.
    // Ne saljemo ovu strukturu direktno preko TCP-a.
    struct Header
    {
        MessageType type;
        std::uint16_t version;
        std::uint32_t payloadLength;
        std::uint32_t requestId;
    };

    enum class FrameResult
    {
        COMPLETE,
        INCOMPLETE,
        INVALID
    };

    // Kodiranje i dekodiranje zaglavlja.
    bool EncodeHeader(
        const Header& header,
        std::uint8_t* output,
        std::size_t capacity);

    bool DecodeHeader(
        const std::uint8_t* input,
        std::size_t available,
        Header& header);

    // Formira celu poruku: HEADER + PAYLOAD.
    bool BuildFrame(
        MessageType type,
        std::uint32_t requestId,
        const std::uint8_t* payload,
        std::size_t payloadLength,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written);

    // Izdvaja jednu kompletnu poruku iz TCP bafera.
    FrameResult ReadFrame(
        const std::uint8_t* input,
        std::size_t available,
        Header& header,
        const std::uint8_t*& payload,
        std::size_t& consumed);

    // Upisivanje polja u payload.
    class Writer
    {
    private:
        std::uint8_t* buffer;
        std::size_t capacity;
        std::size_t position;

    public:
        Writer(
            std::uint8_t* buffer,
            std::size_t capacity);

        bool PutU16(std::uint16_t value);
        bool PutU32(std::uint32_t value);
        bool PutName(const char* utf8Name);

        bool PutTerms(
            std::uint16_t count,
            const std::uint32_t* termIds);

        std::size_t Size() const;
    };

    // Citanje polja iz payload-a.
    class Reader
    {
    private:
        const std::uint8_t* buffer;
        std::size_t length;
        std::size_t position;

    public:
        Reader(
            const std::uint8_t* buffer,
            std::size_t length);

        bool GetU16(std::uint16_t& value);
        bool GetU32(std::uint32_t& value);

        bool GetName(
            char* destination,
            std::size_t capacity);

        bool GetTerms(
            std::uint32_t* destination,
            std::size_t capacity,
            std::uint16_t& count);

        std::size_t Remaining() const;
        bool AtEnd() const;
    };
}
