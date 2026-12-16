
#pragma once

// Definisati pre WinSock2 zaglavlja.
#ifndef FD_SETSIZE
#define FD_SETSIZE 2048
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstddef>
#include <cstdint>

namespace Net
{
    // Izbegavamo naziv ERROR jer je
    // konfliktan sa Windows makroima.
    enum class IoStatus
    {
        OK,
        WOULD_BLOCK,
        CLOSED,
        TIMEOUT,
        IO_FAILURE
    };

    // Inicijalizacija i gasenje WinSock2.
    bool Startup();
    void Cleanup();

    // Promena rezima rada soketa.
    bool SetNonBlocking(
        SOCKET socket,
        bool enabled);

    // Kreiranje TCP listener-a.
    // Port 0 bira slobodan port.
    bool CreateListener(
        const char* ipv4Address,
        std::uint16_t port,
        SOCKET& listener,
        std::uint16_t& actualPort);

    // Povezivanje TCP klijenta.
    bool ConnectTcp(
        const char* ipv4Address,
        std::uint16_t port,
        SOCKET& client);

    // Prihvatanje jedne TCP konekcije.
    IoStatus AcceptOne(
        SOCKET listener,
        SOCKET& accepted);

    // Slanje trenutno dostupnih bajtova.
    IoStatus SendSome(
        SOCKET socket,
        const std::uint8_t* data,
        std::size_t length,
        std::size_t& sent);

    // Prijem trenutno dostupnih bajtova.
    IoStatus ReceiveSome(
        SOCKET socket,
        std::uint8_t* buffer,
        std::size_t capacity,
        std::size_t& received);

    // select() za proveru spremnosti.
    IoStatus WaitReadable(
        SOCKET socket,
        long timeoutMs);

    IoStatus WaitWritable(
        SOCKET socket,
        long timeoutMs);

    // Zatvaranje soketa.
    void CloseSocket(SOCKET& socket);
}
