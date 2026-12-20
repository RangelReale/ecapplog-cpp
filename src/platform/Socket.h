#pragma once

#include "sockpp/stream_socket.h"

// The parts of the sockets API that differ between Windows and the POSIX systems.

namespace ecapplogcpp
{

int lastSocketError();

// Whether the error of a non-blocking connect() means that it is still connecting.
bool isConnecting(int error);

bool wouldBlock(int error);

// Waits until the socket is connected or has room to write, for at most timeoutMs. Returns false
// if neither happened. An error also ends the wait, and the caller finds it on the socket.
bool waitWritable(const sockpp::stream_socket& conn, int timeoutMs);

}
