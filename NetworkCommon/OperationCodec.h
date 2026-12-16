
#pragma once

#include "Protocol.h"

#include <cstddef>
#include <cstdint>

namespace OperationCodec
{
    // Statusi clanova u binarnom protokolu.
    constexpr std::uint16_t MEMBER_PENDING = 0;
    constexpr std::uint16_t MEMBER_CONNECTED = 1;

    enum class DecodeResult
    {
        OK,
        INVALID_REQUEST,
        INVALID_TERM
    };

    // Dekodirani zahtev koji ce kasnije
    // obradjivati OZ.
    struct Request
    {
        Protocol::MessageType operation;
        std::uint32_t requestId;

        char groupName[65];
        char processName[65];
        char targetName[65];

        std::uint16_t termCount;
        std::uint32_t terms[Protocol::MAX_TERMS];
    };

    // Dekodira tacno jedan kompletan zahtev.
    // Ne prihvata RESPONSE ili NOTIFY.
    DecodeResult DecodeRequest(
        const std::uint8_t* frame,
        std::size_t frameLength,
        Request& request);

    // Podaci od kojih se pravi odgovor.
    // Polja zavise od vrste operacije.
    struct Response
    {
        Protocol::MessageType operation;
        Protocol::Status status;

        std::uint16_t memberStatus;
        std::uint16_t acceptedUniqueCount;

        std::uint32_t maxVotes;

        std::uint16_t termCount;
        std::uint32_t terms[Protocol::MAX_TERMS];
    };

    // Uspeh:
    // CONNECT: status clana + konsenzus
    // SEND_TERMS: broj jedinstvenih termina
    // GET_BEST_TERMS: maxVotes + lista termina
    // ADD: status novog clana
    // DELETE: bez dodatnih polja
    //
    // Greska: samo operacija + kod greske.
    bool BuildResponse(
        std::uint32_t requestId,
        const Response& response,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written);

    // Pozitivna promena konsenzusa.
    // requestId je uvek 0.
    bool BuildConsensusNotify(
        std::uint16_t termCount,
        const std::uint32_t* terms,
        std::uint8_t* output,
        std::size_t capacity,
        std::size_t& written);
}
