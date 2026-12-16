
#include "Protocol.h"
#include <cstring>

namespace
{
    // Upis celih brojeva u big-endian formatu.
    void WriteU16(std::uint8_t* p, std::uint16_t v)
    {
        p[0] = static_cast<std::uint8_t>(v >> 8);
        p[1] = static_cast<std::uint8_t>(v);
    }

    void WriteU32(std::uint8_t* p, std::uint32_t v)
    {
        p[0] = static_cast<std::uint8_t>(v >> 24);
        p[1] = static_cast<std::uint8_t>(v >> 16);
        p[2] = static_cast<std::uint8_t>(v >> 8);
        p[3] = static_cast<std::uint8_t>(v);
    }

    std::uint16_t ReadU16(const std::uint8_t* p)
    {
        return static_cast<std::uint16_t>(
            (std::uint16_t(p[0]) << 8) | p[1]
            );
    }

    std::uint32_t ReadU32(const std::uint8_t* p)
    {
        return (std::uint32_t(p[0]) << 24) |
            (std::uint32_t(p[1]) << 16) |
            (std::uint32_t(p[2]) << 8) |
            std::uint32_t(p[3]);
    }

    bool IsContinuation(std::uint8_t c)
    {
        return (c & 0xC0) == 0x80;
    }

    // Provera validnog UTF-8 kodiranja imena.
    bool ValidUtf8(
        const std::uint8_t* text,
        std::size_t length)
    {
        if (!text || length == 0 ||
            length > Protocol::MAX_NAME_BYTES)
            return false;

        std::size_t i = 0;

        while (i < length)
        {
            std::uint8_t a = text[i];

            if (a >= 1 && a <= 0x7F)
            {
                ++i;
                continue;
            }

            if (a >= 0xC2 && a <= 0xDF)
            {
                if (i + 1 >= length ||
                    !IsContinuation(text[i + 1]))
                    return false;

                i += 2;
                continue;
            }

            if (a >= 0xE0 && a <= 0xEF)
            {
                if (i + 2 >= length)
                    return false;

                std::uint8_t b = text[i + 1];
                std::uint8_t c = text[i + 2];

                if (!IsContinuation(b) ||
                    !IsContinuation(c))
                    return false;

                if (a == 0xE0 && b < 0xA0)
                    return false;

                if (a == 0xED && b >= 0xA0)
                    return false;

                i += 3;
                continue;
            }

            if (a >= 0xF0 && a <= 0xF4)
            {
                if (i + 3 >= length)
                    return false;

                std::uint8_t b = text[i + 1];

                if (!IsContinuation(b) ||
                    !IsContinuation(text[i + 2]) ||
                    !IsContinuation(text[i + 3]))
                    return false;

                if (a == 0xF0 && b < 0x90)
                    return false;

                if (a == 0xF4 && b > 0x8F)
                    return false;

                i += 4;
                continue;
            }

            return false;
        }

        return true;
    }

    bool ValidType(Protocol::MessageType type)
    {
        using T = Protocol::MessageType;

        switch (type)
        {
        case T::CONNECT:
        case T::SEND_TERMS:
        case T::GET_BEST_TERMS:
        case T::ADD:
        case T::DELETE_MEMBER:
        case T::RESPONSE:
        case T::CONSENSUS_NOTIFY:
            return true;

        default:
            return false;
        }
    }

    bool ValidHeader(const Protocol::Header& h)
    {
        return ValidType(h.type) &&
            h.version == Protocol::VERSION &&
            h.payloadLength <= Protocol::MAX_PAYLOAD_SIZE &&
            ((h.type ==
                Protocol::MessageType::CONSENSUS_NOTIFY)
                ? h.requestId == 0
                : h.requestId != 0) &&
            (h.type != Protocol::MessageType::GET_BEST_TERMS ||
                h.payloadLength == 0);
    }
}

namespace Protocol
{
    bool EncodeHeader(
        const Header& h,
        std::uint8_t* out,
        std::size_t cap)
    {
        if (!out || cap < HEADER_SIZE ||
            !ValidHeader(h))
            return false;

        WriteU16(out,
            static_cast<std::uint16_t>(h.type));

        WriteU16(out + 2, h.version);
        WriteU32(out + 4, h.payloadLength);
        WriteU32(out + 8, h.requestId);

        return true;
    }

    bool DecodeHeader(
        const std::uint8_t* in,
        std::size_t available,
        Header& h)
    {
        if (!in || available < HEADER_SIZE)
            return false;

        Header candidate = {
            static_cast<MessageType>(ReadU16(in)),
            ReadU16(in + 2),
            ReadU32(in + 4),
            ReadU32(in + 8)
        };

        if (!ValidHeader(candidate))
            return false;

        h = candidate;
        return true;
    }

    bool BuildFrame(
        MessageType type,
        std::uint32_t requestId,
        const std::uint8_t* payload,
        std::size_t length,
        std::uint8_t* out,
        std::size_t capacity,
        std::size_t& written)
    {
        written = 0;

        if (length > MAX_PAYLOAD_SIZE ||
            capacity < HEADER_SIZE + length ||
            (length != 0 && !payload) ||
            !out)
            return false;

        Header h = {
            type,
            VERSION,
            static_cast<std::uint32_t>(length),
            requestId
        };

        if (!EncodeHeader(h, out, capacity))
            return false;

        if (length > 0)
        {
            std::memmove(
                out + HEADER_SIZE,
                payload,
                length
            );
        }

        written = HEADER_SIZE + length;
        return true;
    }

    FrameResult ReadFrame(
        const std::uint8_t* in,
        std::size_t available,
        Header& h,
        const std::uint8_t*& payload,
        std::size_t& consumed)
    {
        consumed = 0;
        payload = nullptr;

        if (!in)
            return FrameResult::INVALID;

        if (available < HEADER_SIZE)
            return FrameResult::INCOMPLETE;

        Header candidate;

        if (!DecodeHeader(in, available, candidate))
            return FrameResult::INVALID;

        std::size_t frameSize =
            HEADER_SIZE + candidate.payloadLength;

        if (available < frameSize)
            return FrameResult::INCOMPLETE;

        h = candidate;
        payload = in + HEADER_SIZE;
        consumed = frameSize;

        return FrameResult::COMPLETE;
    }

    // =========================
    // Writer
    // =========================

    Writer::Writer(
        std::uint8_t* b,
        std::size_t cap)
        : buffer(b), capacity(cap), position(0)
    {
    }

    bool Writer::PutU16(std::uint16_t value)
    {
        if (!buffer ||
            position > capacity ||
            capacity - position < 2)
            return false;

        WriteU16(buffer + position, value);
        position += 2;

        return true;
    }

    bool Writer::PutU32(std::uint32_t value)
    {
        if (!buffer ||
            position > capacity ||
            capacity - position < 4)
            return false;

        WriteU32(buffer + position, value);
        position += 4;

        return true;
    }

    bool Writer::PutName(const char* name)
    {
        if (!name || !buffer ||
            position > capacity)
            return false;

        std::size_t length = 0;

        while (length <= MAX_NAME_BYTES &&
            name[length] != '\0')
            ++length;

        if (length == 0 ||
            length > MAX_NAME_BYTES ||
            !ValidUtf8(
                reinterpret_cast<const std::uint8_t*>(name),
                length) ||
            capacity - position < 2 + length)
            return false;

        WriteU16(
            buffer + position,
            static_cast<std::uint16_t>(length)
        );

        std::memcpy(
            buffer + position + 2,
            name,
            length
        );

        position += 2 + length;
        return true;
    }

    bool Writer::PutTerms(
        std::uint16_t count,
        const std::uint32_t* ids)
    {
        if (!buffer ||
            count > MAX_TERMS ||
            (count > 0 && !ids) ||
            position > capacity ||
            capacity - position <
            2 + std::size_t(count) * 4)
            return false;

        WriteU16(buffer + position, count);

        for (std::size_t i = 0; i < count; i++)
        {
            WriteU32(
                buffer + position + 2 + 4 * i,
                ids[i]
            );
        }

        position += 2 + std::size_t(count) * 4;
        return true;
    }

    std::size_t Writer::Size() const
    {
        return position;
    }

    // =========================
    // Reader
    // =========================

    Reader::Reader(
        const std::uint8_t* b,
        std::size_t len)
        : buffer(b), length(len), position(0)
    {
    }

    std::size_t Reader::Remaining() const
    {
        return position <= length
            ? length - position : 0;
    }

    bool Reader::AtEnd() const
    {
        return position == length;
    }

    bool Reader::GetU16(std::uint16_t& v)
    {
        if (!buffer || Remaining() < 2)
            return false;

        v = ReadU16(buffer + position);
        position += 2;

        return true;
    }

    bool Reader::GetU32(std::uint32_t& v)
    {
        if (!buffer || Remaining() < 4)
            return false;

        v = ReadU32(buffer + position);
        position += 4;

        return true;
    }

    bool Reader::GetName(
        char* dest,
        std::size_t cap)
    {
        if (!buffer || !dest ||
            Remaining() < 2)
            return false;

        std::size_t count =
            ReadU16(buffer + position);

        if (count == 0 ||
            count > MAX_NAME_BYTES ||
            cap <= count ||
            Remaining() < 2 + count ||
            !ValidUtf8(buffer + position + 2, count))
            return false;

        std::memcpy(
            dest,
            buffer + position + 2,
            count
        );

        dest[count] = '\0';
        position += 2 + count;

        return true;
    }

    bool Reader::GetTerms(
        std::uint32_t* dest,
        std::size_t cap,
        std::uint16_t& count)
    {
        count = 0;

        if (!buffer || Remaining() < 2)
            return false;

        std::uint16_t n =
            ReadU16(buffer + position);

        if (n > MAX_TERMS ||
            cap < n ||
            (n > 0 && !dest) ||
            Remaining() < 2 + std::size_t(n) * 4)
            return false;

        for (std::size_t i = 0; i < n; i++)
        {
            dest[i] = ReadU32(
                buffer + position + 2 + i * 4
            );
        }

        position += 2 + std::size_t(n) * 4;
        count = n;

        return true;
    }
}
