
#include "SocketUtils.h"

#include <climits>

#pragma comment(lib, "Ws2_32.lib")

namespace
{
    // Pretvaranje WinSock2 greske u nas status.
    Net::IoStatus TranslateSocketError()
    {
        int error = WSAGetLastError();

        if (error == WSAEWOULDBLOCK)
            return Net::IoStatus::WOULD_BLOCK;

        return Net::IoStatus::IO_FAILURE;
    }

    // select() za jedan soket.
    Net::IoStatus WaitForSocket(
        SOCKET socket,
        long timeoutMs,
        bool read)
    {
        if (socket == INVALID_SOCKET ||
            timeoutMs < 0)
        {
            return Net::IoStatus::IO_FAILURE;
        }

        fd_set sockets;
        FD_ZERO(&sockets);
        FD_SET(socket, &sockets);

        timeval timeout{};
        timeout.tv_sec = timeoutMs / 1000;
        timeout.tv_usec =
            (timeoutMs % 1000) * 1000;

        int result = 0;

        if (read)
        {
            result = select(
                0,
                &sockets,
                nullptr,
                nullptr,
                &timeout
            );
        }
        else
        {
            result = select(
                0,
                nullptr,
                &sockets,
                nullptr,
                &timeout
            );
        }

        if (result == SOCKET_ERROR)
            return Net::IoStatus::IO_FAILURE;

        if (result == 0)
            return Net::IoStatus::TIMEOUT;

        return Net::IoStatus::OK;
    }
}

namespace Net
{
    // Pokretanje WinSock2.
    bool Startup()
    {
        WSADATA data{};

        int result = WSAStartup(
            MAKEWORD(2, 2),
            &data
        );

        if (result != 0)
            return false;

        if (LOBYTE(data.wVersion) != 2 ||
            HIBYTE(data.wVersion) != 2)
        {
            WSACleanup();
            return false;
        }

        return true;
    }

    // Gasenje WinSock2.
    void Cleanup()
    {
        WSACleanup();
    }

    // Postavljanje neblokirajuceg rezima.
    bool SetNonBlocking(
        SOCKET socket,
        bool enabled)
    {
        if (socket == INVALID_SOCKET)
            return false;

        u_long mode = enabled ? 1UL : 0UL;

        return ioctlsocket(
            socket,
            FIONBIO,
            &mode
        ) == 0;
    }

    // Bezbedno zatvaranje soketa.
    void CloseSocket(SOCKET& socket)
    {
        if (socket != INVALID_SOCKET)
        {
            closesocket(socket);
            socket = INVALID_SOCKET;
        }
    }

    // Kreiranje TCP server listener-a.
    bool CreateListener(
        const char* ipv4Address,
        std::uint16_t port,
        SOCKET& listener,
        std::uint16_t& actualPort)
    {
        listener = INVALID_SOCKET;
        actualPort = 0;

        if (ipv4Address == nullptr)
            return false;

        SOCKET socketHandle = socket(
            AF_INET,
            SOCK_STREAM,
            IPPROTO_TCP
        );

        if (socketHandle == INVALID_SOCKET)
            return false;

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);

        if (inet_pton(
            AF_INET,
            ipv4Address,
            &address.sin_addr) != 1)
        {
            CloseSocket(socketHandle);
            return false;
        }

        if (bind(
            socketHandle,
            reinterpret_cast<sockaddr*>(&address),
            sizeof(address)) == SOCKET_ERROR)
        {
            CloseSocket(socketHandle);
            return false;
        }

        if (listen(
            socketHandle,
            SOMAXCONN) == SOCKET_ERROR)
        {
            CloseSocket(socketHandle);
            return false;
        }

        // Preuzimanje stvarnog porta.
        sockaddr_in bound{};
        int boundLength = sizeof(bound);

        if (getsockname(
            socketHandle,
            reinterpret_cast<sockaddr*>(&bound),
            &boundLength) == SOCKET_ERROR)
        {
            CloseSocket(socketHandle);
            return false;
        }

        // Listener mora biti neblokirajuci.
        if (!SetNonBlocking(socketHandle, true))
        {
            CloseSocket(socketHandle);
            return false;
        }

        actualPort = ntohs(bound.sin_port);
        listener = socketHandle;

        return true;
    }

    // Povezivanje TCP klijenta.
    bool ConnectTcp(
        const char* ipv4Address,
        std::uint16_t port,
        SOCKET& client)
    {
        client = INVALID_SOCKET;

        if (ipv4Address == nullptr || port == 0)
            return false;

        SOCKET socketHandle = socket(
            AF_INET,
            SOCK_STREAM,
            IPPROTO_TCP
        );

        if (socketHandle == INVALID_SOCKET)
            return false;

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);

        if (inet_pton(
            AF_INET,
            ipv4Address,
            &address.sin_addr) != 1)
        {
            CloseSocket(socketHandle);
            return false;
        }

        // Pocetno povezivanje je blokirajuce.
        if (connect(
            socketHandle,
            reinterpret_cast<sockaddr*>(&address),
            sizeof(address)) == SOCKET_ERROR)
        {
            CloseSocket(socketHandle);
            return false;
        }

        // Nakon povezivanja prelazimo
        // na neblokirajuci rezim.
        if (!SetNonBlocking(socketHandle, true))
        {
            CloseSocket(socketHandle);
            return false;
        }

        client = socketHandle;
        return true;
    }

    // Prihvatanje jedne konekcije.
    IoStatus AcceptOne(
        SOCKET listener,
        SOCKET& accepted)
    {
        accepted = INVALID_SOCKET;

        if (listener == INVALID_SOCKET)
            return IoStatus::IO_FAILURE;

        SOCKET socketHandle = accept(
            listener,
            nullptr,
            nullptr
        );

        if (socketHandle == INVALID_SOCKET)
            return TranslateSocketError();

        if (!SetNonBlocking(socketHandle, true))
        {
            CloseSocket(socketHandle);
            return IoStatus::IO_FAILURE;
        }

        accepted = socketHandle;
        return IoStatus::OK;
    }

    // Slanje jednog dostupnog dela podataka.
    IoStatus SendSome(
        SOCKET socket,
        const std::uint8_t* data,
        std::size_t length,
        std::size_t& sent)
    {
        sent = 0;

        if (socket == INVALID_SOCKET ||
            (length > 0 && data == nullptr))
        {
            return IoStatus::IO_FAILURE;
        }

        if (length == 0)
            return IoStatus::OK;

        int amount = length > INT_MAX
            ? INT_MAX
            : static_cast<int>(length);

        int result = send(
            socket,
            reinterpret_cast<const char*>(data),
            amount,
            0
        );

        if (result == SOCKET_ERROR)
            return TranslateSocketError();

        if (result == 0)
            return IoStatus::CLOSED;

        sent = static_cast<std::size_t>(result);

        return IoStatus::OK;
    }

    // Prijem jednog dostupnog dela podataka.
    IoStatus ReceiveSome(
        SOCKET socket,
        std::uint8_t* buffer,
        std::size_t capacity,
        std::size_t& received)
    {
        received = 0;

        if (socket == INVALID_SOCKET ||
            buffer == nullptr ||
            capacity == 0)
        {
            return IoStatus::IO_FAILURE;
        }

        int amount = capacity > INT_MAX
            ? INT_MAX
            : static_cast<int>(capacity);

        int result = recv(
            socket,
            reinterpret_cast<char*>(buffer),
            amount,
            0
        );

        if (result == SOCKET_ERROR)
            return TranslateSocketError();

        // recv == 0 znaci zatvorenu vezu.
        if (result == 0)
            return IoStatus::CLOSED;

        received =
            static_cast<std::size_t>(result);

        return IoStatus::OK;
    }

    // Cekanje da soket bude spreman za citanje.
    IoStatus WaitReadable(
        SOCKET socket,
        long timeoutMs)
    {
        return WaitForSocket(
            socket,
            timeoutMs,
            true
        );
    }

    // Cekanje da soket bude spreman za pisanje.
    IoStatus WaitWritable(
        SOCKET socket,
        long timeoutMs)
    {
        return WaitForSocket(
            socket,
            timeoutMs,
            false
        );
    }
}
