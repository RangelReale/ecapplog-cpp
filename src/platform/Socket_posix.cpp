#include "platform/Socket.h"

#include <cerrno>

#include <poll.h>

namespace ecapplogcpp
{

int lastSocketError()
{
	return errno;
}

bool isConnecting(int error)
{
	return error == EINPROGRESS;
}

bool wouldBlock(int error)
{
	return error == EAGAIN || error == EWOULDBLOCK;
}

bool waitWritable(const sockpp::stream_socket& conn, int timeoutMs)
{
	// Not select: it cannot take a descriptor above FD_SETSIZE.
	pollfd fd = {};
	fd.fd = conn.handle();
	fd.events = POLLOUT;
	return ::poll(&fd, 1, timeoutMs) > 0;
}

}
