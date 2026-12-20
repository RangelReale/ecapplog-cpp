#include "ecapplogcpp/Client.h"
#include "catch2/catch.hpp"

#include "sockpp/tcp_acceptor.h"

#include <string>
#include <chrono>
#include <future>
#include <memory>
#include <stdexcept>
#include <thread>

using namespace ecapplogcpp;

// None of these may use the default port: a real viewer can be listening there.

namespace
{

// Connecting here fails at once on every platform, which puts the worker in its
// reconnect wait almost immediately. 127.0.0.1 would not do: Windows retries a
// refused loopback connection for about 2 seconds before reporting it. On Windows
// 0.0.0.0 is not a valid destination; elsewhere it means this host, where nothing
// listens on port 1.
const char* const UNREACHABLE_ADDRESS = "0.0.0.0";
const uint16_t UNREACHABLE_PORT = 1;

// Runs func on its own thread, so that a close() that never returns fails the test
// instead of hanging the whole run. A thread that is stuck can only be abandoned, so
// func must own everything it uses.
template <class Func>
bool finishesWithin(std::chrono::seconds limit, Func func)
{
	std::packaged_task<void()> task(std::move(func));
	auto result = task.get_future();
	std::thread thread(std::move(task));
	if (result.wait_for(limit) != std::future_status::ready)
	{
		thread.detach();
		return false;
	}
	thread.join();
	result.get();
	return true;
}

// Reads one <cmd><size><payload> frame. Returns false if the connection ended first.
bool readFrame(sockpp::tcp_socket& sock, uint8_t& cmd, std::string& payload)
{
	uint32_t size = 0;
	if (sock.read_n(&cmd, sizeof(cmd)) != static_cast<ssize_t>(sizeof(cmd)) ||
		sock.read_n(&size, sizeof(size)) != static_cast<ssize_t>(sizeof(size)))
	{
		return false;
	}
	payload.resize(ntohl(size));
	return sock.read_n(&payload[0], payload.size()) == static_cast<ssize_t>(payload.size());
}

}

TEST_CASE("close does not wait out the reconnect delay", "[Client]") {
	auto elapsed = std::make_shared<std::chrono::steady_clock::duration>();

	REQUIRE( finishesWithin(std::chrono::seconds(30), [elapsed]() {
		Client client("TEST", UNREACHABLE_ADDRESS, UNREACHABLE_PORT);
		client.open();
		client.logNow("INFORMATION", "CATEGORY", "never delivered");
		std::this_thread::sleep_for(std::chrono::milliseconds(500));

		auto start = std::chrono::steady_clock::now();
		client.close();
		*elapsed = std::chrono::steady_clock::now() - start;
	}) );

	// The delay is 5 seconds, about 4.5 of them still to go when close() is called.
	REQUIRE( std::chrono::duration<double>(*elapsed).count() < 2.5 );
}

TEST_CASE("close does not wait for a server that never answers", "[Client]") {
	// Reserved for documentation, so nothing answers there. A network that rejects it at
	// once makes this pass without testing anything.
	const char* const SILENT_ADDRESS = "192.0.2.1";
	auto elapsed = std::make_shared<std::chrono::steady_clock::duration>();

	REQUIRE( finishesWithin(std::chrono::seconds(20), [elapsed, SILENT_ADDRESS]() {
		Client client("TEST", SILENT_ADDRESS, 13991);
		client.open();
		std::this_thread::sleep_for(std::chrono::milliseconds(500));

		auto start = std::chrono::steady_clock::now();
		client.close();
		*elapsed = std::chrono::steady_clock::now() - start;
	}) );
	REQUIRE( std::chrono::duration<double>(*elapsed).count() < 2.5 );

	// With something to send it keeps trying, up to the limit of 5 seconds.
	REQUIRE( finishesWithin(std::chrono::seconds(20), [SILENT_ADDRESS]() {
		Client client("TEST", SILENT_ADDRESS, 13991);
		client.open();
		client.logNow("INFORMATION", "CATEGORY", "never delivered");
		client.close();
	}) );
}

TEST_CASE("close right after open returns", "[Client]") {
	REQUIRE( finishesWithin(std::chrono::seconds(30), []() {
		Client client("TEST", UNREACHABLE_ADDRESS, UNREACHABLE_PORT);
		for (int i = 0; i < 100; i++)
		{
			client.open();
			client.close();
		}
	}) );
}

TEST_CASE("entries are sent, also after reopening", "[Client]") {
	auto received = std::make_shared<std::string>();

	REQUIRE( finishesWithin(std::chrono::seconds(30), [received]() {
		sockpp::initialize();
		sockpp::tcp_acceptor server(sockpp::inet_address("127.0.0.1", 0));
		if (!server)
			throw std::runtime_error("cannot listen: " + server.last_error_str());

		Client client("TEST", "127.0.0.1", server.address().port());
		for (const char* message : { "first", "second" })
		{
			client.open();
			client.logNow("INFORMATION", "CATEGORY", message);

			// The first connection has to be the one that talks: the client must not open
			// another one and drop it.
			sockpp::tcp_socket sock = server.accept();
			uint8_t cmd = 0;
			std::string payload;
			if (readFrame(sock, cmd, payload))
				*received += std::to_string(cmd) + ":" + payload + "\n";

			if (readFrame(sock, cmd, payload))
				*received += std::to_string(cmd) + ":" + payload + "\n";

			client.close();
		}
	}) );

	INFO( *received );
	auto first = received->find("\"message\":\"first\"");
	auto second = received->find("\"message\":\"second\"");
	REQUIRE( received->rfind("99:ECAPPLOG TEST\n0:{", 0) == 0 );
	REQUIRE( first != std::string::npos );
	REQUIRE( second != std::string::npos );
	REQUIRE( received->find("99:ECAPPLOG TEST\n0:{", first) < second );
}

TEST_CASE("close sends the queued entries first", "[Client]") {
	const int COUNT = 20000;
	auto received = std::make_shared<int>(0);

	REQUIRE( finishesWithin(std::chrono::seconds(30), [received, COUNT]() {
		sockpp::initialize();
		auto server = std::make_shared<sockpp::tcp_acceptor>(sockpp::inet_address("127.0.0.1", 0));
		if (!*server)
			throw std::runtime_error("cannot listen: " + server->last_error_str());

		auto reader = std::async(std::launch::async, [server]() {
			int entries = 0;
			sockpp::tcp_socket sock = server->accept();
			uint8_t cmd = 0;
			std::string payload;
			while (readFrame(sock, cmd, payload))
			{
				if (cmd == 0)
					entries++;
			}
			return entries;
		});

		// Closed at once, like a program that logs and exits: the worker may not even have
		// tried to connect yet.
		Client client("TEST", "127.0.0.1", server->address().port());
		client.open();
		for (int i = 0; i < COUNT; i++)
			client.logNow("INFORMATION", "CATEGORY", std::to_string(i));
		client.close();

		*received = reader.get();
	}) );

	REQUIRE( *received == COUNT );
}

TEST_CASE("close gives up on a server that stopped reading", "[Client]") {
	// The limit is 5 seconds; without one, close() never returns.
	REQUIRE( finishesWithin(std::chrono::seconds(20), []() {
		sockpp::initialize();
		// The system completes the connection, and nobody ever reads from it.
		sockpp::tcp_acceptor server(sockpp::inet_address("127.0.0.1", 0));
		if (!server)
			throw std::runtime_error("cannot listen: " + server.last_error_str());

		Client client("TEST", "127.0.0.1", server.address().port());
		client.open();
		// More than the socket buffers of either side can take.
		const std::string message(1024 * 1024, 'x');
		for (int i = 0; i < 64; i++)
			client.logNow("INFORMATION", "CATEGORY", message);
		client.close();
	}) );
}
