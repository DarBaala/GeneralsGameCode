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

// TheSuperHackers @feature Test option -netSim: a bad network in the game's own UDP layer, for tests of matches over
// VPNs such as Radmin VPN or Hamachi on one computer. Only in builds with RTS_BUILD_OPTION_NETWORK_SIMULATION; the
// option does not exist in the builds for players.
//
//   -netSim "delay=80,jitter=20,loss=1,reorder=1,up=5000,break=9000:5,seed=1"
//
// Every packet of the copy is handled, in both directions, lobby and file transfer included. The values are those
// between two copies with the same setting: each copy adds half of delay, jitter and loss when it sends and the other
// half when it receives.
//   delay   ms one way            jitter  ms, spread evenly around the delay
//   loss    percent of packets    reorder percent of packets held back one more delay, so later ones overtake them
//   up      kbit/s that this copy may send, with a queue like a router has
//   break   F:S: from logic frame F everything is lost for S seconds, as when a player's connection breaks
//   seed    for the random numbers, so that a run can be repeated
//   corrupt percent of received game packets in which 1 to 4 bytes are changed behind the CRC (match only)
//   cut     percent of received game packets that are cut to a random shorter length behind the CRC (match only)
// A line with what was really applied is printed every 10 seconds and at the end.

#pragma once

class UDP;
struct sockaddr_in;

class NetworkSimulation
{
public:
	static void setOptions(const char *spec);
	static Bool isEnabled();

	explicit NetworkSimulation(UnsignedShort port);
	~NetworkSimulation();

	/// Instead of UDP::Write: the packet is sent later, or lost. Returns len like a successful write.
	Int write(UDP *sock, const unsigned char *msg, UnsignedInt len, UnsignedInt ip, UnsignedShort port);
	/// Instead of UDP::Read: reads what arrived into the delay queue and returns the next packet that is due, 0 if none.
	Int read(UDP *sock, unsigned char *msg, UnsignedInt len, sockaddr_in *from);
	/// Sends what is due, within the upload limit, and prints the line of what was applied every 10 seconds.
	void update(UDP *sock);
	/// corrupt / cut: damages a received game packet that passed the CRC, as a packet built to do harm would look.
	void damage(unsigned char *data, Int &length);

private:
	struct Impl;
	Impl *m_impl;
};
