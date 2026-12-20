#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "ecapplogcpp/Client.h"
#include "SafeQueue.h"
#include "Cmd.h"

#include "sockpp/inet_address.h"
#include "sockpp/stream_socket.h"

#include "date.h"

#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <sstream>
#include <ctime>

#if !defined(_WIN32)
#include <poll.h>
#endif

namespace ecapplogcpp
{

namespace
{

// How long close() lets the worker go on sending what is still queued.
const std::chrono::seconds CLOSE_TIMEOUT(5);

}

class ConnectionError : public std::runtime_error {
	using std::runtime_error::runtime_error;
};

class Client::Impl
{
public:
	Impl(const std::string& appName, const std::string& address, uint16_t port) :
		_appName(appName), _address(address), _port(port), _isOpen(false), _isRunning(false), _queue()
	{
		// Lasts until the program ends. Started here and not by the worker, so that it is
		// destroyed after a client with static storage, which can still be connected.
		sockpp::initialize();
	}

	void open()
	{
		if (!_isOpen)
		{
			_queue.clear();
			// Set here and not by the worker: a close() that came before the worker got to run
			// would have its false overwritten, and join() would wait forever.
			setRunning(true);
			_thread = std::thread(&Client::Impl::handleConnection, this);
			_isOpen = true;
		}
	}

	void close()
	{
		if (_isOpen)
		{
			setRunning(false);
			_queue.close(); // the worker ends when it has sent the rest
			_thread.join();
			_isOpen = false;
		}
	}

	void log(const std::string& timeStr, const std::string& priority, const std::string& category,
		const std::string& message, const std::string& source, const std::string& color, const std::string& bgcolor, 
		const std::list<std::string>& extraCategories)
	{
		_queue.enqueue(std::make_shared<CmdLog>(timeStr, priority, category, message, source, color, bgcolor, extraCategories));
	}

private:
	void setRunning(bool isRunning)
	{
		{
			std::lock_guard<std::mutex> lock(_runningMutex);
			_isRunning = isRunning;
			_closeDeadline = std::chrono::steady_clock::now() + CLOSE_TIMEOUT;
		}
		_runningChanged.notify_all();
	}

	bool isRunning()
	{
		std::lock_guard<std::mutex> lock(_runningMutex);
		return _isRunning;
	}

	bool closeTimedOut()
	{
		std::lock_guard<std::mutex> lock(_runningMutex);
		return !_isRunning && std::chrono::steady_clock::now() >= _closeDeadline;
	}

	// Waits before the next connection attempt, or until close() is called. The flag is checked
	// with the mutex held, so a close() right before the wait starts is not missed.
	void waitReconnect()
	{
		std::unique_lock<std::mutex> lock(_runningMutex);
		_runningChanged.wait_for(lock, std::chrono::seconds(5), [this]() { return !_isRunning; });
	}

	void handleConnection()
	{
		bool cont = true;
		bool attempted = false;
		// A program that logs and exits can call close() before the first attempt, so its
		// entries still get that one. Once an attempt has failed, close() does not wait for
		// another.
		while (cont && (isRunning() || (!attempted && !_queue.empty())))
		{
			cont = true;
			attempted = true;
			try
			{
				cont = handleConnectionLoop();
			}
			catch (std::exception&)
			{
				// ignore
			}
			if (cont)
				waitReconnect();
		}
	}

	bool handleConnectionLoop()
	{
		auto conn = connect();
		handleBanner(conn);

		std::shared_ptr<Cmd> cmd;
		while (_queue.dequeue(cmd))
		{
			if (closeTimedOut())
				return false;
			try {
				handleCmd(conn, cmd);
			}
			catch (ConnectionError &)
			{
				_queue.reenqueue(cmd);
				throw;
			}
		}
		return false;
	}

	// The socket is non-blocking, because a blocking call would not notice close(): connecting
	// to a server that never answers takes minutes to fail, and writing to one that stopped
	// reading never ends.
	sockpp::stream_socket connect()
	{
		sockpp::inet_address address(_address, _port);
		auto conn = sockpp::stream_socket::create(address.family());
		if (!conn)
			throw ConnectionError("Error creating the socket: " + conn.last_error_str());
		if (!conn.set_non_blocking())
			throw ConnectionError("Error setting the socket to non-blocking: " + conn.last_error_str());

		int error = 0;
		if (::connect(conn.handle(), address.sockaddr_ptr(), address.size()) != 0)
		{
			error = lastSocketError();
			if (isConnecting(error))
			{
				while (!waitWritable(conn))
				{
					// With entries to send, it is worth waiting until the time limit of close().
					if (closeTimedOut() || (!isRunning() && _queue.empty()))
						throw ConnectionError("Closed while connecting.");
				}
				if (!conn.get_option(SOL_SOCKET, SO_ERROR, &error))
					error = conn.last_error();
			}
		}
		if (error != 0)
		{
			std::stringstream err;
			err << "Error connecting to server at " << address
				<< "\n\t" << sockpp::socket::error_str(error);
			throw ConnectionError(err.str());
		}
		return conn;
	}

	void handleBanner(sockpp::stream_socket& conn)
	{
		std::string data("ECAPPLOG ");
		data.append(_appName);
		writeCmd(conn, Command::Command_Banner, data);
	}

	void handleCmd(sockpp::stream_socket& conn, std::shared_ptr<Cmd> cmd)
	{
		std::string data = cmd->marshalJSON();
		writeCmd(conn, cmd->getCommand(), data);
	}

	void writeCmd(sockpp::stream_socket& conn, Command command, const std::string &data)
	{
		// write command
		uint8_t ccmd = static_cast<uint8_t>(command);
		connWrite(conn, &ccmd, sizeof(command));

		// write size
		uint32_t size = htonl(static_cast<uint32_t>(data.size()));
		connWrite(conn, &size, sizeof(size));

		// write data
		connWrite(conn, data.data(), data.size());
	}

	void connWrite(sockpp::stream_socket& conn, const void* buf, size_t n)
	{
		const char* data = static_cast<const char*>(buf);
		while (n > 0)
		{
			ssize_t written = conn.write(data, n);
			if (written > 0) {
				data += written;
				n -= static_cast<size_t>(written);
			}
			else if (wouldBlock(conn.last_error())) {
				if (closeTimedOut())
					throw ConnectionError("Timed out sending the queued entries.");
				waitWritable(conn);
			}
			else if (conn.last_error() == EPIPE) {
				throw ConnectionError("It appears that the socket was closed.");
			}
			else {
				std::stringstream err;
				err << "Error writing to the TCP stream ["
					<< conn.last_error() << "]: "
					<< conn.last_error_str();
				throw ConnectionError(err.str());
			}
		}
	}

	static int lastSocketError()
	{
#if defined(_WIN32)
		return ::WSAGetLastError();
#else
		return errno;
#endif
	}

	static bool isConnecting(int error)
	{
#if defined(_WIN32)
		return error == WSAEWOULDBLOCK;
#else
		return error == EINPROGRESS;
#endif
	}

	static bool wouldBlock(int error)
	{
#if defined(_WIN32)
		return error == WSAEWOULDBLOCK;
#else
		return error == EAGAIN || error == EWOULDBLOCK;
#endif
	}

	// Waits until the socket is connected or has room to write, but only for a moment, so that
	// the caller can check for close(). Returns false if neither happened. An error also ends the
	// wait, and the caller finds it on the socket.
	static bool waitWritable(const sockpp::stream_socket& conn)
	{
		const int intervalMs = 100;
#if defined(_WIN32)
		// Not WSAPoll: before Windows 10 2004 it does not report a connection that failed.
		fd_set writable, failed;
		FD_ZERO(&writable);
		FD_ZERO(&failed);
		FD_SET(conn.handle(), &writable);
		FD_SET(conn.handle(), &failed);
		timeval timeout = {};
		timeout.tv_usec = intervalMs * 1000;
		return ::select(0, nullptr, &writable, &failed, &timeout) > 0;
#else
		// Not select: it cannot take a descriptor above FD_SETSIZE.
		pollfd fd = {};
		fd.fd = conn.handle();
		fd.events = POLLOUT;
		return ::poll(&fd, 1, intervalMs) > 0;
#endif
	}

	std::string _appName, _address;
	uint16_t _port;
	bool _isOpen; // only used by the caller's thread
	bool _isRunning; // guarded by _runningMutex
	std::chrono::steady_clock::time_point _closeDeadline; // guarded by _runningMutex, set by close()
	std::mutex _runningMutex;
	std::condition_variable _runningChanged;
	SafeQueue<std::shared_ptr<Cmd> > _queue;
	std::thread _thread;
};

Client::Client(const std::string& appName, const std::string& address, uint16_t port) :
	_impl(new Client::Impl(appName, address, port))
{
	
}

Client::~Client()
{
	close();
}

void Client::open()
{
	_impl->open();
}

void Client::close()
{
	_impl->close();
}

void Client::log(const std::string& timeStr, const std::string& priority, const std::string& category,
	const std::string& message, const std::string& source, const std::string& color, const std::string& bgcolor, 
	const std::list<std::string>& extraCategories)
{
	_impl->log(timeStr, priority, category, message, source, color, bgcolor, extraCategories);
}

void Client::logNow(const std::string& priority, const std::string& category, const std::string& message,
	const std::string& source, const std::string& color, const std::string& bgcolor, const std::list<std::string>& extraCategories)
{
	logTime(std::chrono::system_clock::now(), priority, category, message, source, color, bgcolor, extraCategories);
}

}
