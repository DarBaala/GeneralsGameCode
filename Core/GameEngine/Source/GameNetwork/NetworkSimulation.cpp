/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/NetworkSimulation.h"
#include "GameNetwork/udp.h"
#include "GameNetwork/NetworkDefs.h"
#include "GameLogic/GameLogic.h"

#include <map>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{
	struct Options
	{
		Bool enabled;
		Int delayMs;
		Int jitterMs;
		Real lossPercent;
		Real reorderPercent;
		Int upKbit;
		UnsignedInt breakFrame;
		Int breakSeconds;
		UnsignedInt seed;
	};
	Options s_options = { FALSE, 0, 0, 0.0f, 0.0f, 0, 0, 0, 1 };

	const size_t MAX_QUEUED = 8192;
	const Int MAX_DATA = 2048;

	struct Packet
	{
		UnsignedInt queuedAt;
		UnsignedInt ip;
		UnsignedShort port;
		sockaddr_in from;
		Int len;
		unsigned char data[MAX_DATA];
	};

	struct Direction
	{
		std::multimap<unsigned long long, Packet> queue;	///< key: due time << 24 | sequence
		UnsignedInt sequence;
		UnsignedInt packets;		///< handed in
		UnsignedInt passed;			///< sent or delivered
		UnsignedInt lost;			///< by the loss setting
		UnsignedInt lostInBreak;
		UnsignedInt queueFull;		///< lost because the queue was full
		UnsignedInt reordered;
		double delaySumMs;
		UnsignedInt bytes;
		Direction() : sequence(0), packets(0), passed(0), lost(0), lostInBreak(0), queueFull(0), reordered(0), delaySumMs(0.0), bytes(0) {}
	};
}

struct NetworkSimulation::Impl
{
	UnsignedShort port;
	UnsignedInt random;
	Direction out;
	Direction in;
	double tokens;			///< bytes that may be sent now
	UnsignedInt lastTokenTime;
	UnsignedInt uploadWaits;
	UnsignedInt breakStart;
	UnsignedInt lastLog;
	Int lastReadResult;

	UnsignedInt nextRandom()
	{
		// xorshift32
		random ^= random << 13;
		random ^= random >> 17;
		random ^= random << 5;
		return random;
	}
	Real random01() { return (nextRandom() & 0xFFFFFF) / (Real)0x1000000; }

	Bool inBreak(UnsignedInt now)
	{
		if (s_options.breakSeconds <= 0)
			return FALSE;
		if (breakStart == 0)
		{
			if (TheGameLogic == nullptr || !TheGameLogic->isInGame() || TheGameLogic->getFrame() < s_options.breakFrame)
				return FALSE;
			breakStart = now;
			printf("netsim port %u: break of %d s starts at frame %u\n", (unsigned)port, s_options.breakSeconds, TheGameLogic->getFrame());
			fflush(stdout);
		}
		const Bool active = now - breakStart < (UnsignedInt)s_options.breakSeconds * 1000;
		if (!active && breakStart != 1)
		{
			printf("netsim port %u: break ends\n", (unsigned)port);
			fflush(stdout);
			breakStart = 1;	// over, never again
		}
		return active && breakStart != 1;
	}

	/// Half of the loss between two copies happens on each side.
	Bool lose()
	{
		if (s_options.lossPercent <= 0.0f)
			return FALSE;
		const Real perSide = 1.0f - sqrtf(1.0f - s_options.lossPercent / 100.0f);
		return random01() < perSide;
	}

	UnsignedInt delayFor(Direction &d)
	{
		Int delay = s_options.delayMs / 2;
		if (s_options.jitterMs > 0)
			delay += (Int)(random01() * s_options.jitterMs) - s_options.jitterMs / 2;
		if (s_options.reorderPercent > 0.0f && random01() * 100.0f < s_options.reorderPercent)
		{
			delay += s_options.delayMs > 20 ? s_options.delayMs : 20;
			++d.reordered;
		}
		return delay > 0 ? (UnsignedInt)delay : 0;
	}

	void enqueue(Direction &d, UnsignedInt now, const unsigned char *msg, Int len, UnsignedInt ip, UnsignedShort toPort, const sockaddr_in *from)
	{
		++d.packets;
		if (inBreak(now)) { ++d.lostInBreak; return; }
		if (lose()) { ++d.lost; return; }
		if (d.queue.size() >= MAX_QUEUED || len > MAX_DATA) { ++d.queueFull; return; }
		Packet p;
		p.queuedAt = now;
		p.ip = ip;
		p.port = toPort;
		if (from != nullptr)
			p.from = *from;
		else
			memset(&p.from, 0, sizeof(p.from));
		p.len = len;
		memcpy(p.data, msg, len);
		const unsigned long long due = (unsigned long long)(now + delayFor(d));
		d.queue.insert(std::make_pair((due << 24) | (d.sequence++ & 0xFFFFFF), p));
	}

	void printLine(const char *when)
	{
		printf("netsim port %u %s: out %u, sent %u, lost %u, lost in break %u, queue full %u, held back %u, avg delay %.1f ms, %u bytes, upload waits %u;"
			" in %u, delivered %u, lost %u, lost in break %u, held back %u, avg delay %.1f ms, %u bytes\n",
			(unsigned)port, when,
			out.packets, out.passed, out.lost, out.lostInBreak, out.queueFull, out.reordered, out.passed ? out.delaySumMs / out.passed : 0.0, out.bytes, uploadWaits,
			in.packets, in.passed, in.lost, in.lostInBreak, in.reordered, in.passed ? in.delaySumMs / in.passed : 0.0, in.bytes);
		fflush(stdout);
	}
};

void NetworkSimulation::setOptions(const char *spec)
{
	Options o = s_options;
	o.enabled = TRUE;
	const char *p = spec;
	while (p != nullptr && *p != '\0')
	{
		char name[16] = {};
		char value[32] = {};
		if (sscanf(p, "%15[^=]=%31[^,]", name, value) == 2)
		{
			if (stricmp(name, "delay") == 0) o.delayMs = atoi(value);
			else if (stricmp(name, "jitter") == 0) o.jitterMs = atoi(value);
			else if (stricmp(name, "loss") == 0) o.lossPercent = (Real)atof(value);
			else if (stricmp(name, "reorder") == 0) o.reorderPercent = (Real)atof(value);
			else if (stricmp(name, "up") == 0) o.upKbit = atoi(value);
			else if (stricmp(name, "break") == 0) { unsigned f = 0; int s = 0; sscanf(value, "%u:%d", &f, &s); o.breakFrame = f; o.breakSeconds = s; }
			else if (stricmp(name, "seed") == 0) o.seed = (UnsignedInt)strtoul(value, nullptr, 10);
		}
		const char *comma = strchr(p, ',');
		p = comma != nullptr ? comma + 1 : nullptr;
	}
	s_options = o;
	printf("netsim: delay %d ms, jitter %d ms, loss %.2f %%, held back %.2f %%, upload %d kbit/s, break %d s at frame %u, seed %u\n",
		o.delayMs, o.jitterMs, (double)o.lossPercent, (double)o.reorderPercent, o.upKbit, o.breakSeconds, o.breakFrame, o.seed);
	fflush(stdout);
}

Bool NetworkSimulation::isEnabled()
{
	return s_options.enabled;
}

NetworkSimulation::NetworkSimulation(UnsignedShort port)
{
	m_impl = new Impl;
	m_impl->port = port;
	m_impl->random = s_options.seed * 2654435761u + port * 40503u + 1u;
	m_impl->tokens = 0.0;
	m_impl->lastTokenTime = timeGetTime();
	m_impl->uploadWaits = 0;
	m_impl->breakStart = 0;
	m_impl->lastLog = timeGetTime();
	m_impl->lastReadResult = 0;
}

NetworkSimulation::~NetworkSimulation()
{
	m_impl->printLine("at the end");
	delete m_impl;
}

Int NetworkSimulation::write(UDP *sock, const unsigned char *msg, UnsignedInt len, UnsignedInt ip, UnsignedShort port)
{
	m_impl->enqueue(m_impl->out, timeGetTime(), msg, (Int)len, ip, port, nullptr);
	update(sock);
	return (Int)len;
}

Int NetworkSimulation::read(UDP *sock, unsigned char *msg, UnsignedInt len, sockaddr_in *from)
{
	const UnsignedInt now = timeGetTime();
	unsigned char buf[MAX_DATA];
	sockaddr_in source;
	Int got;
	while ((got = sock->Read(buf, sizeof(buf), &source)) > 0)
		m_impl->enqueue(m_impl->in, now, buf, got, 0, 0, &source);
	m_impl->lastReadResult = got;

	Direction &d = m_impl->in;
	if (!d.queue.empty())
	{
		std::multimap<unsigned long long, Packet>::iterator it = d.queue.begin();
		if ((it->first >> 24) <= now)
		{
			const Packet &p = it->second;
			const Int n = p.len < (Int)len ? p.len : (Int)len;
			memcpy(msg, p.data, n);
			if (from != nullptr)
				*from = p.from;
			++d.passed;
			d.bytes += n;
			d.delaySumMs += now - p.queuedAt;
			d.queue.erase(it);
			return n;
		}
	}
	return got < 0 ? got : 0;
}

void NetworkSimulation::update(UDP *sock)
{
	const UnsignedInt now = timeGetTime();
	Impl &m = *m_impl;
	if (s_options.upKbit > 0)
	{
		const double bytesPerMs = s_options.upKbit / 8.0;
		m.tokens += (now - m.lastTokenTime) * bytesPerMs;
		const double burst = bytesPerMs * 50.0 > 1500.0 ? bytesPerMs * 50.0 : 1500.0;	// 50 ms worth
		if (m.tokens > burst)
			m.tokens = burst;
	}
	m.lastTokenTime = now;

	Direction &d = m.out;
	while (!d.queue.empty())
	{
		std::multimap<unsigned long long, Packet>::iterator it = d.queue.begin();
		if ((it->first >> 24) > now)
			break;
		const Packet &p = it->second;
		if (s_options.upKbit > 0 && m.tokens < p.len)
		{
			++m.uploadWaits;
			break;
		}
		if (sock->Write(p.data, p.len, p.ip, p.port) <= 0)
			break;
		if (s_options.upKbit > 0)
			m.tokens -= p.len;
		++d.passed;
		d.bytes += p.len;
		d.delaySumMs += now - p.queuedAt;
		d.queue.erase(it);
	}

	if (now - m.lastLog >= 10000)
	{
		m.lastLog = now;
		m.printLine("so far");
	}
}
