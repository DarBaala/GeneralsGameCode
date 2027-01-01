/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////////////
// FILE: FileTransfer.h
// Author: Matthew D. Campbell, December 2002
// Description: File Transfer wrapper using TheNetwork
///////////////////////////////////////////////////////////////////////////////////////

#pragma once

class GameInfo;

// Convenience functions
AsciiString GetBasePathFromPath( AsciiString path );
AsciiString GetBaseFileFromFile( AsciiString fname );
AsciiString GetPreviewFromMap( AsciiString path );
AsciiString GetINIFromMap( AsciiString path );
AsciiString GetStrFileFromMap( AsciiString path );
AsciiString GetSoloINIFromMap( AsciiString path );
AsciiString GetAssetUsageFromMap( AsciiString path );
AsciiString GetReadmeFromMap( AsciiString path );

// TheSuperHackers @feature DarBaala 31/12/2026 The host alone decides how the sending of a file ends, so that nobody starts the
// match without the others. The answers travel as values above 100 in the message that also tells the percent.
enum FileProgressAnswer
{
	FILE_PROGRESS_CANCELLED = 110,	///< a player pressed Cancel and asks the host to stop
	FILE_PROGRESS_REFUSED = 111,		///< a player cannot take this file
	FILE_PROGRESS_GO = 200,					///< host: everybody has the file
	FILE_PROGRESS_STOP = 1000,			///< host: no match. plus 10 * MapTransferEnd plus the slot of the player
};

enum MapTransferEnd
{
	MAP_TRANSFER_DONE,
	MAP_TRANSFER_HOST_CANCELLED,
	MAP_TRANSFER_PLAYER_CANCELLED,
	MAP_TRANSFER_NOT_RECEIVED,
	MAP_TRANSFER_REFUSED,
	MAP_TRANSFER_HOST_LOST,
	MAP_TRANSFER_END_COUNT
};

struct MapTransferResult
{
	MapTransferResult() : end(MAP_TRANSFER_DONE), slot(0), isLocalCancel(FALSE) {}
	MapTransferEnd end;
	Int slot;								///< the player it is about
	AsciiString fileName;		///< without its folder
	Bool isLocalCancel;			///< this player pressed Cancel
};

/// The receivers would accept this file: known kind, not empty, not too big, valid content.
Bool CanTransferFile(const AsciiString &path);

// The meat of file (map) transfers
Bool DoAnyMapTransfers(GameInfo *game, MapTransferResult *result = nullptr);
