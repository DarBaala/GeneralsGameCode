/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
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

#include "PreRTS.h"
#include "GameClient/GameText.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MessageBox.h"
#include "GameClient/SaveLoadFeedback.h"

static UnicodeString getUnicodeSavePath( const AsciiString &filename )
{
	// The path is in the code page of Windows: a user name in Cyrillic is not UTF-8.
	const AsciiString file = TheGameState->getFilePathInSaveDirectory(filename);
	WideChar path[_MAX_PATH];
	if( MultiByteToWideChar( CP_ACP, 0, file.str(), -1, path, ARRAY_SIZE(path) ) == 0 )
		path[0] = 0;
	return UnicodeString( path );
}

void presentSaveResult( const SaveResult &result )
{
	switch( result.saveCode )
	{
		case SC_OK:
		{
			TheInGameUI->message( TheGameText->fetch("GUI:GameSaveComplete") );
			break;
		}
		// A folder that Windows protects, a full disk: the player has to know that there is no save. The one word "error" among
		// the messages of the battle, or nothing at all, looked like success.
		case SC_UNABLE_TO_OPEN_FILE:
		case SC_NO_FILE_AVAILABLE:
		case SC_ERROR:
		{
			UnicodeString msg;
			msg.format( TheGameText->fetch("GUI:ErrorSavingGame"), getUnicodeSavePath(result.filename).str() );
			MessageBoxOk( TheGameText->fetch("GUI:Error"), msg, nullptr );
			break;
		}
		default:
		{
			break;
		}
	}
}

void presentLoadResult( SaveCode result, const AsciiString &filename )
{
	if( result == SC_INVALID_DATA )
	{
		UnicodeString msg;
		msg.format( TheGameText->fetch("GUI:ErrorLoadingGame"), getUnicodeSavePath(filename).str() );
		MessageBoxOk( TheGameText->fetch("GUI:Error"), msg, nullptr );
	}
}
