
#pragma once

#include <cstddef>
#include <cstdint>

namespace ClientProtocol
{
    constexpr std::size_t MAX_FRAME = 4096;
    constexpr std::size_t HEADER_SIZE = 12;
    constexpr std::size_t MAX_PAYLOAD =
        MAX_FRAME - HEADER_SIZE;

    constexpr std::size_t MAX_TERMS = 1000;
    constexpr std::size_t MAX_NAME_BYTES = 64;

    enum MessageType : std::uint16_t
    {
        CONNECT = 1,
        SEND_TERMS = 2,
        GET_BEST_TERMS = 3,
        ADD = 4,
        DELETE_MEMBER = 5,
        RESPONSE = 100,
        CONSENSUS_NOTIFY = 101
    };

    struct IncomingFrame
    {
        std::uint16_t type;
        std::uint32_t requestId;
        std::size_t payloadLength;
        std::uint8_t payload[MAX_PAYLOAD];
    };

    bool BuildConnectPayload(
        const char* groupName,
        const char* processName,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written);

    bool BuildNamePayload(
        const char* name,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written);

    bool BuildTermsPayload(
        const int* terms,
        std::size_t termCount,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written);

    bool BuildRequest(
        std::uint16_t type,
        std::uint32_t requestId,
        const std::uint8_t* payload,
        std::size_t payloadLength,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written);

    bool ParseHeader(
        const std::uint8_t* header,
        IncomingFrame& frame);

    void PrintIncoming(
        const IncomingFrame& frame);
}
