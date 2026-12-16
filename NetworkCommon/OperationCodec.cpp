
#include "OperationCodec.h"

namespace
{
    bool IsRequestOperation(
        Protocol::MessageType type)
    {
        using T = Protocol::MessageType;

        switch (type)
        {
        case T::CONNECT:
        case T::SEND_TERMS:
        case T::GET_BEST_TERMS:
        case T::ADD:
        case T::DELETE_MEMBER:
            return true;

        default:
            return false;
        }
    }

    bool ValidTerms(
        std::uint16_t count,
        const std::uint32_t* terms)
    {
        if (count > Protocol::MAX_TERMS ||
            (count != 0 && terms == nullptr))
            return false;

        for (std::uint16_t i = 0; i < count; ++i)
        {
            if (terms[i] >= Protocol::MAX_TERMS)
                return false;
        }

        return true;
    }
}

namespace OperationCodec
{
    DecodeResult DecodeRequest(
        const std::uint8_t* frame,
        std::size_t frameLength,
        Request& request)
    {
        Protocol::Header header{};
        const std::uint8_t* payload = nullptr;
        std::size_t consumed = 0;

        if (Protocol::ReadFrame(
            frame,
            frameLength,
            header,
            payload,
            consumed)
            != Protocol::FrameResult::COMPLETE ||
            consumed != frameLength ||
            !IsRequestOperation(header.type))
        {
            return DecodeResult::INVALID_REQUEST;
        }

        Request decoded{};

        decoded.operation = header.type;
        decoded.requestId = header.requestId;

        Protocol::Reader reader(
            payload,
            header.payloadLength);

        bool ok = false;

        switch (header.type)
        {
        case Protocol::MessageType::CONNECT:
            ok = reader.GetName(
                decoded.groupName,
                sizeof(decoded.groupName)) &&
                reader.GetName(
                    decoded.processName,
                    sizeof(decoded.processName));
            break;

        case Protocol::MessageType::SEND_TERMS:
            ok = reader.GetTerms(
                decoded.terms,
                Protocol::MAX_TERMS,
                decoded.termCount);
            break;

        case Protocol::MessageType::GET_BEST_TERMS:
            ok = true;
            break;

        case Protocol::MessageType::ADD:
        case Protocol::MessageType::DELETE_MEMBER:
            ok = reader.GetName(
                decoded.targetName,
                sizeof(decoded.targetName));
            break;

        default:
            return DecodeResult::INVALID_REQUEST;
        }

        // Ne prihvatamo nepotpun payload
        // niti nepoznata dodatna polja.
        if (!ok || !reader.AtEnd())
            return DecodeResult::INVALID_REQUEST;

        // Svi ID-jevi moraju biti u opsegu 0..999.
        // Kasnije OZ dodatno proverava granicu
        // konkretne grupe iz konfiguracije.
        if (header.type ==
            Protocol::MessageType::SEND_TERMS &&
            !ValidTerms(
                decoded.termCount,
                decoded.terms))
        {
            return DecodeResult::INVALID_TERM;
        }

        // Menjamo izlaz tek posle validacije.
        request = decoded;

        return DecodeResult::OK;
    }

    bool BuildResponse(
        std::uint32_t requestId,
        const Response& response,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written)
    {
        written = 0;

        if (!IsRequestOperation(
            response.operation) ||
            requestId == 0 ||
            output == nullptr ||
            static_cast<std::uint16_t>(
                response.status) >
            static_cast<std::uint16_t>(
                Protocol::Status::INTERNAL_ERROR))
        {
            return false;
        }

        // Prvo formiramo ceo payload.
        // Tek nakon toga pravimo TCP okvir.
        std::uint8_t payload[
            Protocol::MAX_PAYLOAD_SIZE]{};

            Protocol::Writer writer(
                payload,
                sizeof(payload));

            if (!writer.PutU16(
                static_cast<std::uint16_t>(
                    response.operation)) ||
                !writer.PutU16(
                    static_cast<std::uint16_t>(
                        response.status)))
            {
                return false;
            }

            if (response.status == Protocol::Status::OK)
            {
                switch (response.operation)
                {
                case Protocol::MessageType::CONNECT:
                    if (response.memberStatus >
                        MEMBER_CONNECTED ||
                        !ValidTerms(
                            response.termCount,
                            response.terms) ||
                        !writer.PutU16(
                            response.memberStatus) ||
                        !writer.PutTerms(
                            response.termCount,
                            response.terms))
                    {
                        return false;
                    }
                    break;

                case Protocol::MessageType::SEND_TERMS:
                    if (response.acceptedUniqueCount >
                        Protocol::MAX_TERMS ||
                        !writer.PutU16(
                            response.acceptedUniqueCount))
                    {
                        return false;
                    }
                    break;

                case Protocol::MessageType::GET_BEST_TERMS:
                    if (!ValidTerms(
                        response.termCount,
                        response.terms) ||
                        ((response.maxVotes == 0) !=
                            (response.termCount == 0)) ||
                        !writer.PutU32(
                            response.maxVotes) ||
                        !writer.PutTerms(
                            response.termCount,
                            response.terms))
                    {
                        return false;
                    }
                    break;

                case Protocol::MessageType::ADD:
                    if (response.memberStatus !=
                        MEMBER_PENDING ||
                        !writer.PutU16(
                            response.memberStatus))
                    {
                        return false;
                    }
                    break;

                case Protocol::MessageType::DELETE_MEMBER:
                    // DELETE ima samo operation + status.
                    break;

                default:
                    return false;
                }
            }

            // Za neuspesne operacije nema dodatnih polja.
            return Protocol::BuildFrame(
                Protocol::MessageType::RESPONSE,
                requestId,
                payload,
                writer.Size(),
                output,
                capacity,
                written);
    }

    bool BuildConsensusNotify(
        std::uint16_t termCount,
        const std::uint32_t* terms,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written)
    {
        written = 0;

        // Prazan konsenzus se ne objavljuje.
        if (output == nullptr ||
            termCount == 0 ||
            !ValidTerms(termCount, terms))
        {
            return false;
        }

        std::uint8_t payload[
            Protocol::MAX_PAYLOAD_SIZE]{};

            Protocol::Writer writer(
                payload,
                sizeof(payload));

            if (!writer.PutTerms(termCount, terms))
                return false;

            return Protocol::BuildFrame(
                Protocol::MessageType::CONSENSUS_NOTIFY,
                0,
                payload,
                writer.Size(),
                output,
                capacity,
                written);
    }
}
