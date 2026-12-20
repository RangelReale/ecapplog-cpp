#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "platform/Socket.h"

namespace ecapplogcpp
{

int lastSocketError()
{
	return ::WSAGetLastError();
}

bool isConnecting(int error)
{
	return error == WSAEWOULDBLOCK;
}

bool wouldBlock(int error)
{
	return error == WSAEWOULDBLOCK;
}

bool waitWritable(const sockpp::stream_socket& conn, int timeoutMs)
{
	// Not WSAPoll: before Windows 10 2004 it does not report a connection that failed.
	fd_set writable, failed;
	FD_ZERO(&writable);
	FD_ZERO(&failed);
	FD_SET(conn.handle(), &writable);
	FD_SET(conn.handle(), &failed);
	timeval timeout = {};
	timeout.tv_sec = timeoutMs / 1000;
	timeout.tv_usec = (timeoutMs % 1000) * 1000;
	return ::select(0, nullptr, &writable, &failed, &timeout) > 0;
}

}
