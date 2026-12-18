
#include "ClientProtocol.h"

#include <cstdio>
#include <cstring>

namespace
{
    void WriteU16(
        std::uint8_t* dst,
        std::uint16_t value)
    {
        dst[0] = static_cast<std::uint8_t>(
            value >> 8);

        dst[1] = static_cast<std::uint8_t>(
            value);
    }

    void WriteU32(
        std::uint8_t* dst,
        std::uint32_t value)
    {
        dst[0] = static_cast<std::uint8_t>(
            value >> 24);

        dst[1] = static_cast<std::uint8_t>(
            value >> 16);

        dst[2] = static_cast<std::uint8_t>(
            value >> 8);

        dst[3] = static_cast<std::uint8_t>(
            value);
    }

    std::uint16_t ReadU16(
        const std::uint8_t* src)
    {
        return static_cast<std::uint16_t>(
            (static_cast<std::uint16_t>(
                src[0]) << 8) | src[1]);
    }

    std::uint32_t ReadU32(
        const std::uint8_t* src)
    {
        return
            (static_cast<std::uint32_t>(
                src[0]) << 24) |
            (static_cast<std::uint32_t>(
                src[1]) << 16) |
            (static_cast<std::uint32_t>(
                src[2]) << 8) |
            static_cast<std::uint32_t>(src[3]);
    }

    bool AppendName(
        const char* name,
        std::uint8_t* out,
        std::size_t capacity,
        std::size_t& used)
    {
        if (name == nullptr || out == nullptr)
            return false;

        std::size_t length = std::strlen(name);

        if (length == 0 ||
            length > ClientProtocol::MAX_NAME_BYTES ||
            used > capacity ||
            2 + length > capacity - used)
        {
            return false;
        }

        // Server dodatno proverava UTF-8.
        // Odbijamo kontrolne ASCII bajtove.
        for (std::size_t i = 0; i < length; ++i)
        {
            unsigned char c =
                static_cast<unsigned char>(name[i]);

            if (c < 32 || c == 127)
                return false;
        }

        WriteU16(
            out + used,
            static_cast<std::uint16_t>(length));

        used += 2;

        std::memcpy(
            out + used,
            name,
            length);

        used += length;

        return true;
    }

    const char* StatusName(
        std::uint16_t status)
    {
        switch (status)
        {
        case 0:
            return "OK";

        case 1:
            return "INVALID_REQUEST";

        case 2:
            return "NOT_IN_GROUP";

        case 3:
            return "NOT_FOUND";

        case 4:
            return "ALREADY_EXISTS";

        case 5:
            return "INVALID_TERM";

        case 6:
            return "BUSY";

        case 7:
            return "INTERNAL_ERROR";

        default:
            return "UNKNOWN_STATUS";
        }
    }

    const char* OperationName(
        std::uint16_t operation)
    {
        switch (operation)
        {
        case ClientProtocol::CONNECT:
            return "CONNECT";

        case ClientProtocol::SEND_TERMS:
            return "SEND_TERMS";

        case ClientProtocol::GET_BEST_TERMS:
            return "GET_BEST_TERMS";

        case ClientProtocol::ADD:
            return "ADD";

        case ClientProtocol::DELETE_MEMBER:
            return "DELETE_MEMBER";

        default:
            return "UNKNOWN_OPERATION";
        }
    }

    void PrintTerms(
        const std::uint8_t* payload,
        std::size_t length,
        std::size_t countOffset)
    {
        if (length < countOffset + 2)
        {
            std::printf(
                "Neispravan format liste termina.\n");

            return;
        }

        std::uint16_t count =
            ReadU16(payload + countOffset);

        if (count > ClientProtocol::MAX_TERMS ||
            length != countOffset + 2 +
            4 * static_cast<std::size_t>(count))
        {
            std::printf(
                "Neispravna duzina liste termina.\n");

            return;
        }

        std::printf(
            "  Broj termina: %u\n  Termini:",
            static_cast<unsigned>(count));

        if (count == 0)
            std::printf(" (nema)");

        for (std::size_t i = 0; i < count; ++i)
        {
            std::uint32_t id = ReadU32(
                payload + countOffset + 2 + 4 * i);

            std::printf(
                " %u",
                static_cast<unsigned>(id));
        }

        std::printf("\n");
    }
}

namespace ClientProtocol
{
    bool BuildConnectPayload(
        const char* groupName,
        const char* processName,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written)
    {
        written = 0;

        if (!AppendName(
            groupName,
            output,
            capacity,
            written))
        {
            return false;
        }

        return AppendName(
            processName,
            output,
            capacity,
            written);
    }

    bool BuildNamePayload(
        const char* name,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written)
    {
        written = 0;

        return AppendName(
            name,
            output,
            capacity,
            written);
    }

    bool BuildTermsPayload(
        const int* terms,
        std::size_t termCount,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written)
    {
        written = 0;

        if (output == nullptr ||
            termCount > MAX_TERMS ||
            capacity < 2 + 4 * termCount ||
            (termCount != 0 && terms == nullptr))
        {
            return false;
        }

        // Dozvoljeni ID-jevi termina: 0..999.
        for (std::size_t i = 0;
            i < termCount;
            ++i)
        {
            if (terms[i] < 0 || terms[i] >= 1000)
                return false;
        }

        WriteU16(
            output,
            static_cast<std::uint16_t>(termCount));

        for (std::size_t i = 0;
            i < termCount;
            ++i)
        {
            WriteU32(
                output + 2 + 4 * i,
                static_cast<std::uint32_t>(
                    terms[i]));
        }

        written = 2 + 4 * termCount;

        return true;
    }

    bool BuildRequest(
        std::uint16_t type,
        std::uint32_t requestId,
        const std::uint8_t* payload,
        std::size_t payloadLength,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written)
    {
        written = 0;

        if (type < CONNECT ||
            type > DELETE_MEMBER ||
            requestId == 0 ||
            output == nullptr ||
            (payloadLength != 0 &&
                payload == nullptr) ||
            payloadLength > MAX_PAYLOAD ||
            capacity < HEADER_SIZE + payloadLength)
        {
            return false;
        }

        WriteU16(output, type);
        WriteU16(output + 2, 1);

        WriteU32(
            output + 4,
            static_cast<std::uint32_t>(
                payloadLength));

        WriteU32(
            output + 8,
            requestId);

        if (payloadLength != 0)
        {
            std::memcpy(
                output + HEADER_SIZE,
                payload,
                payloadLength);
        }

        written = HEADER_SIZE + payloadLength;

        return true;
    }

    bool ParseHeader(
        const std::uint8_t* header,
        IncomingFrame& frame)
    {
        if (header == nullptr)
            return false;

        std::uint16_t type =
            ReadU16(header);

        std::uint16_t version =
            ReadU16(header + 2);

        std::uint32_t length =
            ReadU32(header + 4);

        std::uint32_t requestId =
            ReadU32(header + 8);

        if (version != 1 ||
            length > MAX_PAYLOAD ||
            (type != RESPONSE &&
                type != CONSENSUS_NOTIFY) ||
            (type == RESPONSE && requestId == 0) ||
            (type == CONSENSUS_NOTIFY &&
                requestId != 0))
        {
            return false;
        }

        frame.type = type;
        frame.requestId = requestId;
        frame.payloadLength = length;

        return true;
    }

    void PrintIncoming(
        const IncomingFrame& frame)
    {
        if (frame.type == CONSENSUS_NOTIFY)
        {
            std::printf(
                "\n[NOTIFY] Novi zajednicki termini:\n");

            PrintTerms(
                frame.payload,
                frame.payloadLength,
                0);

            return;
        }

        if (frame.payloadLength < 4)
        {
            std::printf(
                "\n[RESPONSE] Neispravan payload.\n");

            return;
        }

        std::uint16_t op =
            ReadU16(frame.payload);

        std::uint16_t status =
            ReadU16(frame.payload + 2);

        std::printf(
            "\n[RESPONSE] requestId=%u | %s | %s (%u)\n",
            static_cast<unsigned>(frame.requestId),
            OperationName(op),
            StatusName(status),
            static_cast<unsigned>(status));

        if (status != 0)
            return;

        if (op == GET_BEST_TERMS)
        {
            if (frame.payloadLength < 10)
            {
                std::printf(
                    "Neispravan GET_BEST_TERMS odgovor.\n");

                return;
            }

            std::uint32_t maxVotes =
                ReadU32(frame.payload + 4);

            std::printf(
                "  Najveci broj glasova: %u\n",
                static_cast<unsigned>(maxVotes));

            PrintTerms(
                frame.payload,
                frame.payloadLength,
                8);
        }
        else if (frame.payloadLength > 4)
        {
            std::printf(
                "  Dodatni podaci odgovora: %zu bajtova.\n",
                frame.payloadLength - 4);
        }
    }
}
