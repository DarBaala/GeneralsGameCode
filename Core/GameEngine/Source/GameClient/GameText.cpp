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

//----------------------------------------------------------------------------
//
//                       Westwood Studios Pacific.
//
//                       Confidential Information
//                Copyright(C) 2001 - All Rights Reserved
//
//----------------------------------------------------------------------------
//
// Project:   RTS3
//
// File name: GameText.cpp
//
// Created:   11/07/01
//
//----------------------------------------------------------------------------

//----------------------------------------------------------------------------
//         Includes
//----------------------------------------------------------------------------

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include <string>

#include "GameClient/GameText.h"
#include "Common/Language.h"
#include "Common/GameLanguage.h"
#include "Common/MatchLog.h"
#include "Common/Registry.h"
#include "GameClient/LanguageFilter.h"
#include "Common/Debug.h"
#include "Common/UnicodeString.h"
#include "Common/AsciiString.h"
#include "Common/GlobalData.h"
#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/version.h"




//----------------------------------------------------------------------------
//         Externals
//----------------------------------------------------------------------------

#if defined(RTS_DEBUG)
Bool g_useStringFile = TRUE;
#endif


//----------------------------------------------------------------------------
//         Defines
//----------------------------------------------------------------------------

#define CSF_ID ( ('C'<<24) | ('S'<<16) | ('F'<<8) | (' ') )
#define CSF_LABEL ( ('L'<<24) | ('B'<<16) | ('L'<<8) | (' ') )
#define CSF_STRING ( ('S'<<24) | ('T'<<16) | ('R'<<8) | (' ') )
#define CSF_STRINGWITHWAVE ( ('S'<<24) | ('T'<<16) | ('R'<<8) | ('W') )
#define CSF_VERSION 3

#define STRING_FILE 0
#define CSF_FILE 1
#define MAX_UITEXT_LENGTH (10*1024)
//----------------------------------------------------------------------------
//         Private Types
//----------------------------------------------------------------------------

//===============================
// StringInfo
//===============================

struct StringInfo
{
	AsciiString			label;
	UnicodeString		text;
	AsciiString			speech;
};

struct StringLookUp
{
	AsciiString		*label;
	StringInfo		*info;
};

//===============================
// CSFHeader
//===============================

struct CSFHeader
{
	Int id;
	Int version;
	Int num_labels;
	Int num_strings;
	Int skip;
	Int langid;

};

//===============================
// struct NoString
//===============================

struct NoString
{
	struct NoString *next;
	UnicodeString text;
};


//===============================
// GameTextManager
//===============================

class GameTextManager : public GameTextInterface
{
	public:

		GameTextManager();
		virtual ~GameTextManager() override;

		virtual void					init() override;						///< Initializes the text system
		virtual void					deinit();					///< Shuts down the text system
		virtual void					update() override {};			///< update text manager
		virtual void					reset() override;					///< Resets the text system

		virtual UnicodeString fetch( const Char *label, Bool *exists = nullptr ) override;		///< Returns the associated labeled unicode text
		virtual UnicodeString fetch( AsciiString label, Bool *exists = nullptr ) override;		///< Returns the associated labeled unicode text
		virtual UnicodeString fetchFormat( const Char *label, ... ) override;
		virtual UnicodeString fetchOrSubstitute( const Char *label, const WideChar *substituteText ) override;
		virtual UnicodeString fetchOrSubstituteFormat( const Char *label, const WideChar *substituteFormat, ... ) override;
		virtual UnicodeString fetchOrSubstituteFormatVA( const Char *label, const WideChar *substituteFormat, va_list args ) override;

		virtual AsciiStringVec& getStringsWithLabelPrefix(AsciiString label) override;

		virtual void					initMapStringFile( const AsciiString& filename ) override;

	protected:

		Int							m_textCount;
		Int							m_maxLabelLen;
		Char						m_buffer[MAX_UITEXT_LENGTH];
		Char						m_buffer2[MAX_UITEXT_LENGTH];
		Char						m_buffer3[MAX_UITEXT_LENGTH];
		WideChar				m_tbuffer[MAX_UITEXT_LENGTH*2];

		StringInfo			*m_stringInfo;
		StringLookUp		*m_stringLUT;
		Bool						m_initialized;
#if defined(RTS_DEBUG)
		Bool						m_jabberWockie;
		Bool						m_munkee;
#endif
		NoString				*m_noStringList;
		Int							m_useStringFile;
		LanguageID			m_language;
		UnicodeString		m_failed;
		Bool						m_russianAdditions;	///< the Russian text is loaded: missing labels come from s_russianTextFixes

		StringInfo			*m_mapStringInfo;
		StringLookUp		*m_mapStringLUT;
		Int							m_mapTextCount;

		/// m_asciiStringVec will be altered every time that getStringsWithLabelPrefix is called,
		/// so don't simply store a pointer to it.
		AsciiStringVec			m_asciiStringVec;

		void						stripSpaces ( WideChar *string );
		void						removeLeadingAndTrailing ( Char *m_buffer );
		void						readToEndOfQuote( File *file, Char *in, Char *out, Char *wavefile, Int maxBufLen );
		void						reverseWord ( Char *file, Char *lp );
		void						translateCopy( WideChar *outbuf, Char *inbuf );
		Bool						getStringCount( const Char *filename, Int& textCount );
		Bool						getCSFInfo ( const Char *filename );
		Bool						parseCSF(  const Char *filename );
		Bool						parseStringFile( const char *filename );
		Bool						parseMapStringFile( const char *filename );
		Bool						readLine( char *buffer, Int max, File *file );
		Char						readChar( File *file );
		void						applyRussianTextFixes();
		void						correctRussianText( const char *label, const WideChar *wrong, const WideChar *right );
		void						correctRussianMapTexts();
#if RTS_TEST_SYNC_CHECK
		void						dumpTexts() const;
#endif
};

static int __cdecl			compareLUT ( const void *,  const void*);
//----------------------------------------------------------------------------
//         Private Data
//----------------------------------------------------------------------------

namespace
{
	// TheSuperHackers @fix Corrections of the Russian texts. The localisation belongs to Siberian Studio and its file is never
	// changed: a correction applies only when the loaded text is Russian and equals the wrong text, or when the label is missing.
	struct RussianTextFix
	{
		const char *label;
		const WideChar *wrong;	///< nullptr: the label is missing in the Russian file
		const WideChar *right;
	};
	const RussianTextFix s_russianTextFixes[] =
	{
		{ "GUI:DisplayOptions", L"\x041D\x0410\x0421\x0422\x0420\x0419\x041E\x041A\x0418 \x042D\x041A\x0420\x0410\x041D\x0410", L"\x041D\x0410\x0421\x0422\x0420\x041E\x0419\x041A\x0418 \x042D\x041A\x0420\x0410\x041D\x0410" },	// typing error
		{ "GUI:ScrollSpeed", L"\x0421\x041A\x041E\x0420\x041E\x0421\x0422\x042C \x041F\x0420\x041E\x041A\x0423\x0420\x0423\x0422\x041A\x0418", L"\x0421\x041A\x041E\x0420\x041E\x0421\x0422\x042C \x041F\x0420\x041E\x041A\x0420\x0423\x0422\x041A\x0418" },	// typing error
		{ "GUI:OverwriteReplayTitle", L"\x041F\x0415\x0420\x0415\x0417\x0410\x041F\x0418\x0421\x0422\x0410\x042C \x041F\x041E\x0412\x0422\x041E\x0420", L"\x041F\x0415\x0420\x0415\x0417\x0410\x041F\x0418\x0421\x0410\x0422\x042C \x041F\x041E\x0412\x0422\x041E\x0420" },	// typing error
		{ "GUI:FollowDescription", L"\x0420\x0435\x0436\x0438\x043C \x0441\x043B\x0435\x0434\x043E\x0432\x0430\x043D\x0438\x044F \x0432\x044B\x0434\x0435\x043B\x0435\x043D\x043D\x043E\x0433\x043E \x043E\x044A\x0431\x0435\x043A\x0442\x0430(\x043E\x0432) \x0437\x0430 \x0434\x0440\x0443\x0433\x0438\x043C.", L"\x0420\x0435\x0436\x0438\x043C \x0441\x043B\x0435\x0434\x043E\x0432\x0430\x043D\x0438\x044F \x0432\x044B\x0434\x0435\x043B\x0435\x043D\x043D\x043E\x0433\x043E \x043E\x0431\x044A\x0435\x043A\x0442\x0430(\x043E\x0432) \x0437\x0430 \x0434\x0440\x0443\x0433\x0438\x043C." },	// typing error
		{ "TOOLTIP:RestartGame", L"\x041F\x0435\x0440\x0435\x0438\x0433\x0440\x0430\x0442\x044C \x0438\x0433\x0440\x0443 \x0441 \x0442\x0435\x043C\x0435 \x0436\x0435 \x043D\x0430\x0441\x0442\x0440\x043E\x0439\x043A\x0430\x043C\x0438", L"\x041F\x0435\x0440\x0435\x0438\x0433\x0440\x0430\x0442\x044C \x0438\x0433\x0440\x0443 \x0441 \x0442\x0435\x043C\x0438 \x0436\x0435 \x043D\x0430\x0441\x0442\x0440\x043E\x0439\x043A\x0430\x043C\x0438" },	// typing error
		{ "TOOLTIP:UseStats", L"\x0412\x043B\x044E\x0447\x0438\x0442\x044C\\\x0432\x044B\x043A\x043B\x044E\x0447\x0438\x0442\x044C \x0432\x043D\x0435\x0441\x0435\x043D\x0438\x0435 \x0441\x0442\x0430\x0442\x0438\x0441\x0442\x0438\x043A\x0438 \x044D\x0442\x043E\x0439 \x0438\x0433\x0440\x044B \x043D\x0430 \x043E\x0444\x0438\x0446\x0438\x0430\x043B\x044C\x043D\x043E\x043C \x0441\x0435\x0440\x0432\x0435\x0440\x0435 \x00AB" L"C&C. \x0413\x0435\x043D\x0435\x0440\x0430\x043B\x044B. \x0427\x0430\x0441 \x0440\x0430\x0441\x043F\x043B\x0430\x0442\x044B\x00BB", L"\x0412\x043A\x043B\x044E\x0447\x0438\x0442\x044C\\\x0432\x044B\x043A\x043B\x044E\x0447\x0438\x0442\x044C \x0432\x043D\x0435\x0441\x0435\x043D\x0438\x0435 \x0441\x0442\x0430\x0442\x0438\x0441\x0442\x0438\x043A\x0438 \x044D\x0442\x043E\x0439 \x0438\x0433\x0440\x044B \x043D\x0430 \x043E\x0444\x0438\x0446\x0438\x0430\x043B\x044C\x043D\x043E\x043C \x0441\x0435\x0440\x0432\x0435\x0440\x0435 \x00AB" L"C&C. \x0413\x0435\x043D\x0435\x0440\x0430\x043B\x044B. \x0427\x0430\x0441 \x0440\x0430\x0441\x043F\x043B\x0430\x0442\x044B\x00BB" },	// typing error
		{ "GUI:SuperweaponParticleUplinkCannon", L"\x041C\x0430\x043B\x0435\x043A\x0443\x043B\x044F\x0440\x043D\x0430\x044F \x043F\x0443\x0448\x043A\x0430", L"\x041C\x043E\x043B\x0435\x043A\x0443\x043B\x044F\x0440\x043D\x0430\x044F \x043F\x0443\x0448\x043A\x0430" },	// typing error
		{ "TOOLTIP:SuperWeapons", L"\x0421\x0443\x043F\x0435\x0440 \x043E\x0440\x0443\x0436\x0438\x0435. \x041C\x0430\x043B\x0435\x043A\x0443\x043B\x044F\x0440\x043D\x0430\x044F \x043F\x0443\x0448\x043A\x0430, \x044F\x0434\x0435\x0440\x043D\x0430\x044F \x0440\x0430\x043A\x0435\x0442\x0430 \x0438 \x0442.\x043F.", L"\x0421\x0443\x043F\x0435\x0440 \x043E\x0440\x0443\x0436\x0438\x0435. \x041C\x043E\x043B\x0435\x043A\x0443\x043B\x044F\x0440\x043D\x0430\x044F \x043F\x0443\x0448\x043A\x0430, \x044F\x0434\x0435\x0440\x043D\x0430\x044F \x0440\x0430\x043A\x0435\x0442\x0430 \x0438 \x0442.\x043F." },	// typing error
		{ "GUI:Rank8Required", L"\x0422\x0420\x0415\x0411\x0423\x0415\x0422\x0421\x042F \x0417\x0412\x0410\x041D\x0418\x0415 - \x0433\x0435\x043D\x0435\x0440\x0430\x043B 4 \x0440\x0430\x043D\x0433\x0430", L"\x0422\x0420\x0415\x0411\x0423\x0415\x0422\x0421\x042F \x0417\x0412\x0410\x041D\x0418\x0415 - \x0433\x0435\x043D\x0435\x0440\x0430\x043B 5 \x0440\x0430\x043D\x0433\x0430" },	// the powers of this row need rank 5 for every side
		{ "GUI:DrawScrollAnchor", L"Draw scroll anchor", L"\x041F\x043E\x043A\x0430\x0437\x044B\x0432\x0430\x0442\x044C \x0442\x043E\x0447\x043A\x0443 \x043F\x0440\x043E\x043A\x0440\x0443\x0442\x043A\x0438" },	// left in English
		{ "GUI:MoveScrollAnchor", L"Move scroll anchor", L"\x041F\x043E\x0434\x0432\x0438\x0436\x043D\x0430\x044F \x0442\x043E\x0447\x043A\x0430 \x043F\x0440\x043E\x043A\x0440\x0443\x0442\x043A\x0438" },	// left in English
		{ "GUI:ShowProps", L"Show Props", L"\x041F\x043E\x043A\x0430\x0437\x044B\x0432\x0430\x0442\x044C \x0434\x0435\x043A\x043E\x0440\x0430\x0446\x0438\x0438" },	// left in English
		{ "TOOLTIP:ShowProps", L"Toggle displaying game props. On can be slower", L"\x041F\x0435\x0440\x0435\x043A\x043B\x044E\x0447\x0430\x0442\x0435\x043B\x044C \x043F\x043E\x043A\x0430\x0437\x0430 \x0434\x0435\x043A\x043E\x0440\x0430\x0446\x0438\x0439. \x0412\x043A\x043B\x044E\x0447\x0435\x043D\x0438\x0435 \x043C\x043E\x0436\x0435\x0442 \x0437\x0430\x043C\x0435\x0434\x043B\x0438\x0442\x044C \x0438\x0433\x0440\x0443" },	// left in English
		{ "GUI:ControlBarBack", nullptr, L"\x041D\x0410\x0417\x0410\x0414" },
		{ "GUI:ControlBarMoneyDisplayIncome", nullptr, L"$ %ls +%ls/\x043C\x0438\x043D" },
		{ "GUI:CRCMismatchDetails", nullptr, L"\x0418\x0433\x0440\x0430:%8.8X \x041F\x043E\x0432\x0442\x043E\x0440:%8.8X \x041A\x0430\x0434\x0440:%d" },
		{ "GUI:PathfindingCrashPrevented", nullptr, L"\x041D\x0430 \x043A\x0430\x0434\x0440\x0435 %u \x043F\x0440\x0435\x0434\x043E\x0442\x0432\x0440\x0430\x0449\x0451\x043D \x0441\x0431\x043E\x0439 \x043F\x043E\x0438\x0441\x043A\x0430 \x043F\x0443\x0442\x0438, \x0434\x0430\x043B\x044C\x0448\x0435 \x0440\x0430\x0431\x043E\x0442\x0430\x0435\x0442 \x0438\x0441\x043F\x0440\x0430\x0432\x043B\x0435\x043D\x043D\x044B\x0439 \x043F\x043E\x0438\x0441\x043A \x043F\x0443\x0442\x0438." },
		{ "GUI:ReplayLoadFailed", nullptr, L"\x0424\x0430\x0439\x043B \x043F\x043E\x0432\x0442\x043E\x0440\x0430 \x043D\x0435 \x0443\x0434\x0430\x043B\x043E\x0441\x044C \x043E\x0442\x043A\x0440\x044B\x0442\x044C, \x0438\x043B\x0438 \x043E\x043D \x043F\x043E\x0432\x0440\x0435\x0436\x0434\x0451\x043D." },
		{ "GUI:ReplayLoadFailedTitle", nullptr, L"\x041F\x041E\x0412\x0422\x041E\x0420 \x041D\x0415 \x0417\x0410\x0413\x0420\x0423\x0416\x0415\x041D" },
		{ "GUI:ReplayMapNotFound", nullptr, L"\x041F\x043E\x0432\x0442\x043E\x0440 \x043D\x0435\x043B\x044C\x0437\x044F \x0437\x0430\x0433\x0440\x0443\x0437\x0438\x0442\x044C: \x043A\x0430\x0440\x0442\x0430 \x043D\x0435 \x043D\x0430\x0439\x0434\x0435\x043D\x0430 \x043D\x0430 \x044D\x0442\x043E\x043C \x043A\x043E\x043C\x043F\x044C\x044E\x0442\x0435\x0440\x0435." },
		{ "GUI:ReplayMapNotFoundTitle", nullptr, L"\x041A\x0410\x0420\x0422\x0410 \x041D\x0415 \x041D\x0410\x0419\x0414\x0415\x041D\x0410" },
		{ "GUI:Resync", nullptr, L"\x0418\x0433\x0440\x043E\x043A\x0438 \x043F\x043E\x0442\x0435\x0440\x044F\x043B\x0438 \x0441\x0438\x043D\x0445\x0440\x043E\x043D\x0438\x0437\x0430\x0446\x0438\x044E. \x0421\x0438\x043D\x0445\x0440\x043E\x043D\x0438\x0437\x0430\x0446\x0438\x044F \x0441 \x0445\x043E\x0441\x0442\x043E\x043C..." },
		{ "GUI:SaveGameLoadFailed", nullptr, L"\x0424\x0430\x0439\x043B \x0441\x043E\x0445\x0440\x0430\x043D\x0451\x043D\x043D\x043E\x0439 \x0438\x0433\x0440\x044B \x043D\x0435 \x0443\x0434\x0430\x043B\x043E\x0441\x044C \x043E\x0442\x043A\x0440\x044B\x0442\x044C, \x0438\x043B\x0438 \x043E\x043D \x043F\x043E\x0432\x0440\x0435\x0436\x0434\x0451\x043D." },
		{ "GUI:SaveGameLoadFailedTitle", nullptr, L"\x0421\x041E\x0425\x0420\x0410\x041D\x0415\x041D\x0418\x0415 \x041D\x0415 \x0417\x0410\x0413\x0420\x0423\x0416\x0415\x041D\x041E" },
		{ "GUI:SelectNextIdleWorker", nullptr, L"\x0421\x043B\x0435\x0434\x0443\x044E\x0449\x0438\x0439 \x0441\x0432\x043E\x0431\x043E\x0434\x043D\x044B\x0439 \x0440\x0430\x0431\x043E\x0447\x0438\x0439" },
		{ "GUI:SelectNextIdleWorkerDescription", nullptr, L"\x0412\x044B\x0431\x0440\x0430\x0442\x044C \x0441\x043B\x0435\x0434\x0443\x044E\x0449\x0435\x0433\x043E \x0441\x0432\x043E\x0431\x043E\x0434\x043D\x043E\x0433\x043E \x0440\x0430\x0431\x043E\x0447\x0435\x0433\x043E" },
		{ "GUI:SetLogicTimeScaleFps", nullptr, L"\x0421\x043A\x043E\x0440\x043E\x0441\x0442\x044C \x043B\x043E\x0433\x0438\x043A\x0438 %u \x043A\x0430\x0434\x0440/\x0441 (\x043D\x0430 \x0434\x0435\x043B\x0435 %u, \x0434\x043E\x043B\x044F %.02f)" },
		{ "GUI:SetMaxRenderFps", nullptr, L"\x041F\x0440\x0435\x0434\x0435\x043B \x043A\x0430\x0434\x0440\x043E\x0432 %u \x043A\x0430\x0434\x0440/\x0441" },
		{ "GUI:SetUncappedLogicTimeScaleFps", nullptr, L"\x0421\x043A\x043E\x0440\x043E\x0441\x0442\x044C \x043B\x043E\x0433\x0438\x043A\x0438 \x0431\x0435\x0437 \x043F\x0440\x0435\x0434\x0435\x043B\x0430 (\x043D\x0430 \x0434\x0435\x043B\x0435 %u, \x0434\x043E\x043B\x044F %.02f)" },
		{ "GUI:SetUncappedRenderFps", nullptr, L"\x041F\x0440\x0435\x0434\x0435\x043B \x043A\x0430\x0434\x0440\x043E\x0432 \x0441\x043D\x044F\x0442" },
		{ "GUI:VeryHigh", nullptr, L"\x041E\x0447\x0435\x043D\x044C \x0432\x044B\x0441\x043E\x043A\x0430\x044F" },
		{ "GUI:LanguageFilter", nullptr, L"\x0424\x0438\x043B\x044C\x0442\x0440 \x0431\x0440\x0430\x043D\x0438" },
		{ "GUI:Quit", nullptr, L"\x0412\x042B\x0425\x041E\x0414" },
		{ "Chat:Players", nullptr, L"\x041F\x043E\x043A\x0430\x0437\x044B\x0432\x0430\x0442\x044C \x0432\x044B\x0431\x0440\x0430\x043D\x043D\x044B\x0445 \x0438\x0433\x0440\x043E\x043A\x043E\x0432" },
		{ "Version:GameTitle", nullptr, L"\x0434\x043B\x044F %ls" },
		{ "CREDITS:CustomIntroPretext", nullptr, L"\x0418\x0433\x0440\x0443 \x0443\x043B\x0443\x0447\x0448\x0438\x043B\x0438" },
		{ "CONTROLBAR:DeployAAMines", nullptr, L"\x041C\x0438\x043D\x044B \x041F\x0412\x041E" },	// the button of a general's power in Contra
		{ "Tooltip:LoadProgress", nullptr, L"\x0425\x043E\x0434 \x0437\x0430\x0433\x0440\x0443\x0437\x043A\x0438" },
	};

	// The spelling mistakes and the texts left in English of both games: s_russianTextCorrections and s_russianMapTexts.
#include "RussianTextFixes.inl"

	// TheSuperHackers @fix The Russian texts call the GLA the "International" Liberation Army and shorten it accordingly.
	// It is the Global Liberation Army, and the short name is the usual one, as in Contra. All words keep their endings.
	const WideChar s_russianGlaShortWrong[] = L"\x041C\x0410\x041E";
	const WideChar s_russianGlaShortRight[] = L"\x0413\x041B\x0410";
	const WideChar s_russianGlaLongWrong[] = L"\x0435\x0436\x0434\x0443\x043D\x0430\x0440\x043E\x0434\x043D";	// without the first letter
	const WideChar s_russianGlaLongRight[] = L"\x043B\x043E\x0431\x0430\x043B\x044C\x043D";
	const WideChar s_russianArmy[] = L" \x0430\x0440\x043C\x0438";

	Bool isRussianLetter(WideChar c)
	{
		return (c >= 0x0410 && c <= 0x044F) || c == 0x0401 || c == 0x0451;
	}

	// returns false when the text does not name the GLA
	Bool correctRussianGlaName(std::wstring &text)
	{
		Bool changed = FALSE;
		const size_t shortLen = ARRAY_SIZE(s_russianGlaShortWrong) - 1;
		for (size_t at = text.find(s_russianGlaShortWrong); at != std::wstring::npos; at = text.find(s_russianGlaShortWrong, at + shortLen))
		{
			if ((at > 0 && isRussianLetter(text[at - 1])) || (at + shortLen < text.length() && isRussianLetter(text[at + shortLen])))
				continue;
			text.replace(at, shortLen, s_russianGlaShortRight);
			changed = TRUE;
		}
		const size_t longLen = ARRAY_SIZE(s_russianGlaLongWrong) - 1;
		for (size_t at = text.find(s_russianGlaLongWrong, 1); at != std::wstring::npos; at = text.find(s_russianGlaLongWrong, at + 1))
		{
			const WideChar first = text[at - 1];
			const size_t ending = 2;
			if ((first != 0x041C && first != 0x043C) || text.compare(at + longLen + ending < text.length() ? at + longLen + ending : text.length(), ARRAY_SIZE(s_russianArmy) - 1, s_russianArmy) != 0)
				continue;
			text[at - 1] = first == 0x041C ? 0x0413 : 0x0433;
			text.replace(at, longLen, s_russianGlaLongRight);
			changed = TRUE;
		}
		return changed;
	}
}



//----------------------------------------------------------------------------
//         Public Data
//----------------------------------------------------------------------------

GameTextInterface *TheGameText = nullptr;

//----------------------------------------------------------------------------
//         Private Prototypes
//----------------------------------------------------------------------------



//----------------------------------------------------------------------------
//         Private Functions
//----------------------------------------------------------------------------



//----------------------------------------------------------------------------
//         Public Functions
//----------------------------------------------------------------------------

//============================================================================
// CreateGameTextInterface
//============================================================================

GameTextInterface* CreateGameTextInterface()
{
	return NEW GameTextManager;
}


//============================================================================
// GameTextManager::GameTextManager
//============================================================================

GameTextManager::GameTextManager()
:	m_textCount(0),
	m_maxLabelLen(0),
	m_stringInfo(nullptr),
	m_stringLUT(nullptr),
	m_initialized(FALSE),
	m_noStringList(nullptr),
#if defined(RTS_DEBUG)
	m_jabberWockie(FALSE),
	m_munkee(FALSE),
	m_useStringFile(g_useStringFile),
#else
	m_useStringFile(TRUE),
#endif
	m_mapStringInfo(nullptr),
	m_mapStringLUT(nullptr),
	m_failed(L"***FATAL*** String Manager failed to initialize properly"),
	m_russianAdditions(FALSE)
{
	for(Int i=0; i < MAX_UITEXT_LENGTH; i++)
	{
		m_buffer[i] = 0;
		m_buffer2[i] = 0;
		m_buffer3[i] = 0;
	}
}

//============================================================================
// GameTextManager::~GameTextManager
//============================================================================

GameTextManager::~GameTextManager()
{
	deinit();
}

//============================================================================
// GameTextManager::init
//============================================================================

extern const Char *g_strFile;
extern const Char *g_csfFile;

void GameTextManager::init()
{
	AsciiString csfFile;
	csfFile.format(g_csfFile, GameLanguage::getTextFolder("generals.csf").str());
	const AsciiString ownFile = GameLanguage::getTextFile();
	const Char *const strFile = ownFile.isNotEmpty() ? ownFile.str() : g_strFile;
	MatchLog::event("language: game %s; texts %s, voices %s", GameLanguage::getEditionNote().str(), GameLanguage::isRussianText() ? "Russian" : "of the game", GameLanguage::getVoiceFolder().str());
	Int format;

	if ( m_initialized )
	{
		return;
	}

	m_initialized = TRUE;

	m_maxLabelLen = 0;
#if defined(RTS_DEBUG)
	if(TheGlobalData)
	{
		m_jabberWockie = TheGlobalData->m_jabberOn;
		m_munkee = 	TheGlobalData->m_munkeeOn;
	}
#endif

	if ( m_useStringFile && getStringCount( strFile, m_textCount ) )
	{
		format = STRING_FILE;
	}
	else if ( getCSFInfo ( csfFile.str() ) )
	{
		format = CSF_FILE;
	}
	else
	{
		return;
	}

	if( m_textCount == 0 )
	{
		return;
	}

	//Allocate StringInfo Array

	m_stringInfo = NEW StringInfo[m_textCount];

	if( m_stringInfo == nullptr )
	{
		deinit();
		return;
	}

	if ( format == STRING_FILE )
	{
		if( parseStringFile( strFile ) == FALSE )
		{
			deinit();
			return;
		}
	}
	else
	{
		if ( !parseCSF ( csfFile.str() ) )
		{
			deinit();
			return;
		}
	}

	m_stringLUT = NEW StringLookUp[m_textCount];

	StringLookUp *lut = m_stringLUT;
	StringInfo *info = m_stringInfo;

	for ( Int i = 0; i < m_textCount; i++ )
	{
		lut->info = info;
		lut->label = &info->label;
		lut++;
		info++;
	}

	qsort( m_stringLUT, m_textCount, sizeof(StringLookUp), compareLUT  );

	applyRussianTextFixes();
#if RTS_TEST_SYNC_CHECK
	dumpTexts();
#endif
}

//============================================================================
// GameTextManager::applyRussianTextFixes
//============================================================================

void GameTextManager::applyRussianTextFixes()
{
	m_russianAdditions = FALSE;
	// Russian when a common label has Cyrillic letters (the Russian file says US English in its header)
	Bool russian = FALSE;
	const char *const probes[] = { "GUI:Back", "GUI:Options", "GUI:Cancel" };
	for (size_t p = 0; p < ARRAY_SIZE(probes) && !russian; ++p)
	{
		AsciiString probe = probes[p];
		StringLookUp key;
		key.info = nullptr;
		key.label = &probe;
		const StringLookUp *found = (const StringLookUp *)bsearch(&key, m_stringLUT, m_textCount, sizeof(StringLookUp), compareLUT);
		if (found == nullptr)
			continue;
		for (const WideChar *c = found->info->text.str(); *c != 0; ++c)
		{
			if (*c >= 0x0410 && *c <= 0x044F)
			{
				russian = TRUE;
				break;
			}
		}
	}
	if (!russian)
		return;

	m_russianAdditions = TRUE;
	for (size_t i = 0; i < ARRAY_SIZE(s_russianTextFixes); ++i)
	{
		const RussianTextFix &fix = s_russianTextFixes[i];
		if (fix.wrong != nullptr)
			correctRussianText(fix.label, fix.wrong, fix.right);
	}
	for (size_t i = 0; i < ARRAY_SIZE(s_russianTextCorrections); ++i)
	{
		const RussianTextFix &fix = s_russianTextCorrections[i];
		correctRussianText(fix.label, fix.wrong, fix.right);
	}

	for (Int t = 0; t < m_textCount; ++t)
	{
		std::wstring text = m_stringInfo[t].text.str();
		if (correctRussianGlaName(text))
			m_stringInfo[t].text = text.c_str();
	}
}

//============================================================================
// GameTextManager::correctRussianText
//============================================================================

void GameTextManager::correctRussianText( const char *label, const WideChar *wrong, const WideChar *right )
{
	AsciiString name = label;
	StringLookUp key;
	key.info = nullptr;
	key.label = &name;
	StringLookUp *found = (StringLookUp *)bsearch(&key, m_stringLUT, m_textCount, sizeof(StringLookUp), compareLUT);
	if (found == nullptr)
		return;

	// The file of Contra has some labels twice, and any of them can be the one that is found later.
	while (found > m_stringLUT && compareLUT(found - 1, &key) == 0)
		--found;
	for (const StringLookUp *const end = m_stringLUT + m_textCount; found < end && compareLUT(found, &key) == 0; ++found)
	{
		if (found->info->text.compare(wrong) == 0)
			found->info->text = right;
	}
}

//============================================================================
// GameTextManager::correctRussianMapTexts
//============================================================================

void GameTextManager::correctRussianMapTexts()
{
	if (!m_russianAdditions)
		return;

	for (Int t = 0; t < m_mapTextCount; ++t)
	{
		for (size_t i = 0; i < ARRAY_SIZE(s_russianMapTexts); ++i)
		{
			if (m_mapStringInfo[t].text.compare(s_russianMapTexts[i].wrong) == 0)
			{
				m_mapStringInfo[t].text = s_russianMapTexts[i].right;
				break;
			}
		}
	}
}

#if RTS_TEST_SYNC_CHECK
//============================================================================
// GameTextManager::dumpTexts
//============================================================================

// Test builds only: writes all texts as they are shown (UTF-16) into the file named by TEXTDUMP.
void GameTextManager::dumpTexts() const
{
	const char *const filename = getenv("TEXTDUMP");
	FILE *const file = filename != nullptr ? fopen(filename, "ab") : nullptr;
	if (file == nullptr)
		return;
	const StringInfo *const lists[] = { m_stringInfo, m_mapStringInfo };
	const Int counts[] = { m_textCount, m_mapStringInfo != nullptr ? m_mapTextCount : 0 };
	for (Int l = 0; l < ARRAY_SIZE(lists); ++l)
	{
		for (Int t = 0; t < counts[l]; ++t)
		{
			UnicodeString line;
			line.format(L"%d\x01%hs\x01", l, lists[l][t].label.str());
			line.concat(lists[l][t].text);
			line.concat(L"\x02");
			fwrite(line.str(), sizeof(WideChar), line.getLength(), file);
		}
	}
	fclose(file);
}
#endif

//============================================================================
// GameTextManager::deinit
//============================================================================

void GameTextManager::deinit()
{

	delete [] m_stringInfo;
	m_stringInfo = nullptr;

	delete [] m_stringLUT;
	m_stringLUT = nullptr;

	m_textCount = 0;
	m_russianAdditions = FALSE;

	NoString *noString = m_noStringList;

	DEBUG_LOG_RAW(("\n"));
	DEBUG_LOG(("*** Missing strings ***"));
	while ( noString )
	{
		DEBUG_LOG(("*** %ls ***", noString->text.str()));
		NoString *next = noString->next;
		delete noString;
		noString = next;
	}
	DEBUG_LOG(("*** End missing strings ***"));
	DEBUG_LOG_RAW(("\n"));

	m_noStringList = nullptr;

	m_initialized = FALSE;
}

//============================================================================
// GameTextManager::reset
//============================================================================

void GameTextManager::reset()
{
	delete [] m_mapStringInfo;
	m_mapStringInfo = nullptr;

	delete [] m_mapStringLUT;
	m_mapStringLUT = nullptr;
}


//============================================================================
// GameTextManager::stripSpaces
//============================================================================

void GameTextManager::stripSpaces ( WideChar *string )
{
	WideChar *str, *ptr;
	WideChar ch, last = 0;
	Int skipall = TRUE;

	str = ptr = string;

	while ( (ch = *ptr++) != 0 )
	{
		if ( ch == ' '  )
		{
			if ( last == ' ' || skipall )
			{
				continue;
			}
		}

		if ( ch == '\n' || ch == '\t' )
		{
				// remove last space
				if ( last == ' ' )
				{
					str--;
				}

				skipall = TRUE;		// skip all spaces
				last = *str++ = ch;
				continue;
		}

		last = *str++ = ch;
		skipall = FALSE;
	}

	if ( last == ' ' )
	{
		str--;
	}

	*str = 0;
}

//============================================================================
// GameTextManager::removeLeadingAndTrailing
//============================================================================

void GameTextManager::removeLeadingAndTrailing ( Char *buffer )
{
	Char *first, *ptr;
	Char ch;

	ptr = first = buffer;

	while ( (ch = *first) != 0 && iswspace ( ch ))
	{
			first++;
	}

	while ( (*ptr++ = *first++) != 0 );

	ptr -= 2;

	while ( (ptr > buffer) && (ch = *ptr) != 0 && iswspace ( ch ) )
	{
		ptr--;
	}

	ptr++;
	*ptr = 0;
}

//============================================================================
// GameTextManager::readToEndOfQuote
//============================================================================

void GameTextManager::readToEndOfQuote( File *file, Char *in, Char *out, Char *wavefile, Int maxBufLen )
{
	Int slash = FALSE;
	Int state = 0;
	Int line_start = FALSE;
	Char ch;
	Int ccount = 0;
	Int len = 0;
	Int done = FALSE;

	while ( maxBufLen )
	{
		// get next Char

		if ( in )
		{
			if ( (ch = *in++) == 0 )
			{
				in = nullptr; // have exhausted the input m_buffer
				ch = readChar ( file );
			}
		}
		else
		{
			ch = readChar ( file );
		}

		if ( ch == EOF )
		{
			return ;
		}

		if ( ch == '\n' )
		{
			line_start = TRUE;
			slash = FALSE;
			ccount = 0;
			ch = ' ';
		}
		else if ( ch == '\\' && !slash)
		{
			slash = TRUE;
		}
		else if ( ch == '\\' && slash)
		{
			slash = FALSE;
		}
		else if ( ch == '"' && !slash )
		{
			break; // done
		}
		else
		{
			slash = FALSE;
		}

		if ( iswspace ( ch ))
		{
			ch = ' ';
		}

		*out++ = ch;
		maxBufLen--;
	}

	*out = 0;

	while ( !done )
	{
		// get next Char

		if ( in )
		{
			if ( (ch = *in++) == 0 )
			{
				in = nullptr; // have exhausted the input m_buffer
				ch = readChar ( file );
			}
		}
		else
		{
			ch = readChar ( file );
		}

		if ( ch == '\n' || ch == EOF )
		{
			break;
		}

		switch ( state )
		{

			case 0:
				if ( iswspace ( ch ) || ch == '=' )
				{
					break;
				}

				state = 1;
				FALLTHROUGH;
			case 1:
				if ( ( ch >= 'a' && ch <= 'z') || ( ch >= 'A' && ch <='Z') || (ch >= '0' && ch <= '9') || ch == '_' )
				{
					*wavefile++ = ch;
					len++;
					break;
				}
				state = 2;
				FALLTHROUGH;
			case 2:
				break;
		}
	}

	*wavefile = 0;

	if ( len )
	{
		if ( ( ch = *(wavefile-1)) >= '0' && ch <= '9' )
		{
			*wavefile++ = 'e';
			*wavefile = 0;
		}
	}

}


//============================================================================
// GameTextManager::reverseWord
//============================================================================

void GameTextManager::reverseWord ( Char *file, Char *lp )
{
	Int first = TRUE;
	Char f, l;
	Bool ok = TRUE;

	while ( ok )
	{
		if ( file >= lp )
		{
			return;
		}

		f = *file;
		l = *lp;

		if ( first )
		{
			if ( f >= 'A' && f <= 'Z' )
			{
				if ( l >= 'a' && l <= 'z' )
				{
					f = (f - 'A') + 'a';
					l = (l - 'a') + 'A';
				}
			}

			first = FALSE;
		}

		*lp-- = f;
		*file++ = l;

	}

}

//============================================================================
// GameTextManager::translateCopy
//============================================================================

void GameTextManager::translateCopy( WideChar *outbuf, Char *inbuf )
{
	Int slash = FALSE;

#if defined(RTS_DEBUG)
	if ( m_jabberWockie )
	{
		static Char buffer[MAX_UITEXT_LENGTH*2];
		Char *firstLetter = nullptr, *lastLetter;
		Char *b = buffer;
		Int formatWord = FALSE;
		Char ch;

		while ( (ch = *inbuf++) != 0 )
		{
			if ( ! (( ch >= 'a' && ch <= 'z') || ( ch >= 'A' && ch <= 'Z' )))
			{
				if ( firstLetter )
				{
					if ( !formatWord )
					{
						lastLetter = b-1;
						reverseWord ( firstLetter, lastLetter );
					}
					firstLetter = nullptr;
					formatWord = FALSE;
				}
				*b++ = ch;
				if ( ch == '\\' )
				{
					*b++ = *inbuf++;
				}
				if ( ch == '%' )
				{
					while ( (ch = *inbuf++) != 0 && !( (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')))
					{
						*b++ = ch;
					}
					*b++ = ch;
				}
			}
			else
			{
				if ( !firstLetter )
				{
					firstLetter = b;
				}

				*b++ = ch;

			}
		}

		if ( firstLetter )
		{
			lastLetter = b-1;
			reverseWord ( firstLetter, lastLetter );
		}

		*b++ = 0;
		inbuf = buffer;
	}
	else if( m_munkee )
	{
		wcscpy(outbuf, L"Munkee");
		return;
	}
#endif

	while( *inbuf != '\0' )
	{
		if( slash == TRUE )
		{
			slash = FALSE;

			switch( *inbuf )
			{
				// in case end of string is reached
				// should never happen!!!
				case '\0':
					return;

				case '\\':
					*outbuf++ = '\\';
					break;

				case '\'':
					*outbuf++ = '\'';
					break;

				case '\"':
					*outbuf++ = '\"';
					break;

				case '\?':
					*outbuf++ = '\?';
					break;

				case 't':
					*outbuf++ = '\t';
					break;

				case 'n':
					*outbuf++ = '\n';
					break;

				default:
					*outbuf++ = *inbuf & 0x00FF;
					break;
			}
		}
		else if( *inbuf != '\\' )
		{
			*outbuf++ = *inbuf & 0x00FF;
		}
		else
			slash = TRUE;

		inbuf++;
	}
	*outbuf= 0;
}

//============================================================================
// GameTextManager::getStringCount
//============================================================================

Bool GameTextManager::getStringCount( const char *filename, Int& textCount )
{
	Bool ok = TRUE;

	textCount = 0;

	File *file;
	file = TheFileSystem->openFile(filename, File::READ | File::TEXT);
	DEBUG_LOG(("Looking in %s for string file", filename));

	if ( file == nullptr )
	{
		return FALSE;
	}

	while(ok)
	{
		if( !readLine( m_buffer, sizeof( m_buffer) -1, file ) )
			break;
		removeLeadingAndTrailing ( m_buffer );

		if( m_buffer[0] == '"' )
		{
				Int len = strlen(m_buffer);
				m_buffer[ len ] = '\n';
				m_buffer[ len+1] = 0;
			readToEndOfQuote( file, &m_buffer[1], m_buffer2, m_buffer3, MAX_UITEXT_LENGTH );
		}
		else if( stricmp( m_buffer, "END") == 0 )
		{
			textCount++;
		}
	}

	textCount += 500;
	file->close();
	file = nullptr;
	return TRUE;
}

//============================================================================
// GameTextManager::getCSFInfo
//============================================================================

Bool GameTextManager::getCSFInfo ( const Char *filename )
{
	CSFHeader header;
	Bool ok = FALSE;
	File *file = TheFileSystem->openFile(filename, File::READ | File::BINARY);
	DEBUG_LOG(("Looking in %s for compiled string file", filename));

	if ( file != nullptr )
	{
		if ( file->read( &header, sizeof ( header )) == sizeof ( header ) )
		{
			if ( header.id == CSF_ID )
			{
				m_textCount = header.num_labels;

				if ( header.version >= 2 )
				{
					m_language = (LanguageID) header.langid;
				}
				else
				{
					m_language = LANGUAGE_ID_US;
				}

				ok = TRUE;
			}
		}

		file->close();
		file = nullptr;
	}

	return ok;
}

//============================================================================
// GameTextManager::parseCSF
//============================================================================

Bool GameTextManager::parseCSF( const Char *filename )
{
	File *file;
	Int id;
	Int len;
	Int listCount = 0;
	Bool ok = FALSE;
	CSFHeader header;

	file = TheFileSystem->openFile(filename, File::READ | File::BINARY);

	if ( file == nullptr )
	{
		return FALSE;
	}

	if (  file->read ( &header, sizeof ( CSFHeader)) != sizeof ( CSFHeader) )
	{
		return FALSE;
	}

	while( file->read ( &id, sizeof (id)) == sizeof ( id) )
	{
		Int num;
		Int num_strings;

		if ( id != CSF_LABEL )
		{
			goto quit;
		}

		file->read ( &num_strings, sizeof ( Int ));

		file->read ( &len, sizeof ( Int ) );

		if ( len )
		{
			file->read ( m_buffer, len );
		}

		m_buffer[len] = 0;

		m_stringInfo[listCount].label = m_buffer;


		if ( len > m_maxLabelLen )
		{
			m_maxLabelLen = len;
		}

		num = 0;

		while ( num < num_strings )
		{
		 	file->read ( &id, sizeof ( Int ) );

			if ( id != CSF_STRING && id != CSF_STRINGWITHWAVE )
			{
				goto quit;
			}

		 	file->read ( &len, sizeof ( Int ) );

			if ( len )
			{
				file->read ( m_tbuffer, len*sizeof(WideChar) );
			}

			if ( num == 0 )
			{
				// only use the first string found
				m_tbuffer[len] = 0;

				{
					WideChar *ptr;

					ptr = m_tbuffer;

					while ( *ptr )
					{
						*ptr = ~*ptr;
						ptr++;
					}
				}

				stripSpaces ( m_tbuffer );
				m_stringInfo[listCount].text = m_tbuffer;
			}

			if ( id == CSF_STRINGWITHWAVE )
			{
			 	file->read ( &len, sizeof ( Int ) );
				if ( len )
				{
					file->read ( m_buffer, len );
				}
				m_buffer[len] = 0;

				if ( num == 0 && len )
				{
					// only use the first string found
					m_stringInfo[listCount].speech = m_buffer;
				}

			}

			num++;
		}

		listCount++;
	}

	ok = TRUE;

quit:

	file->close();
	file = nullptr;

	return ok;
}


//============================================================================
// GameTextManager::parseStringFile
//============================================================================

Bool GameTextManager::parseStringFile( const char *filename )
{
	Int listCount = 0;
	Bool ok = TRUE;

	File *file = TheFileSystem->openFile(filename, File::READ | File::TEXT);

	if ( file == nullptr )
	{
		return FALSE;
	}

	while( ok )
	{
		Int len;
		if( !readLine( m_buffer, MAX_UITEXT_LENGTH, file ))
		{
			break;
		}

		removeLeadingAndTrailing ( m_buffer );

		if( ( *(unsigned short *)m_buffer == 0x2F2F) || !m_buffer[0])			//	0x2F2F is Hex for //
			continue;

		// make sure label is unique

		for ( Int i = 0; i < listCount; i++ )
		{
			if ( stricmp ( m_stringInfo[i].label.str(), m_buffer ) == 0)
			{
				DEBUG_CRASH ( ("String label '%s' multiply defined!", m_buffer ));
			}
		}

		m_stringInfo[listCount].label = m_buffer;
		len = strlen ( m_buffer );


		if ( len > m_maxLabelLen )
		{
			m_maxLabelLen = len;
		}

		Bool readString = FALSE;
		while( ok )
		{
			if (!readLine ( m_buffer, sizeof(m_buffer)-1, file ))
			{
				DEBUG_CRASH (("Unexpected end of string file"));
				ok = FALSE;
				goto quit;
			}

			removeLeadingAndTrailing ( m_buffer );

			if( m_buffer[0] == '"' )
			{
				len = strlen(m_buffer);
				m_buffer[ len ] = '\n';
				m_buffer[ len+1] = 0;
				readToEndOfQuote( file, &m_buffer[1], m_buffer2, m_buffer3, MAX_UITEXT_LENGTH );


				if ( readString )
				{
					// only one string per label allows
						DEBUG_CRASH ( ("String label '%s' has more than one string defined!", m_stringInfo[listCount].label.str()));
				}
				else
				{
					// Copy string into new home
					translateCopy( m_tbuffer, m_buffer2 );
					stripSpaces ( m_tbuffer );

					m_stringInfo[listCount].text = m_tbuffer ;
					m_stringInfo[listCount].speech = m_buffer3;
					readString = TRUE;
				}
			}
			else if ( stricmp ( m_buffer, "END" ) == 0)
			{
				break;
			}
		}

		listCount++;
	}

quit:

	file->close();
	file = nullptr;

	return ok;
}

//============================================================================
// GameTextManager::initMapStringFile
//============================================================================

void GameTextManager::initMapStringFile( const AsciiString& filename )
{
	m_mapTextCount = 0;
	getStringCount( filename.str(), m_mapTextCount );

	m_mapStringInfo = NEW StringInfo[m_mapTextCount];

	parseMapStringFile( filename.str() );

	m_mapStringLUT = NEW StringLookUp[m_mapTextCount];

	StringLookUp *lut = m_mapStringLUT;
	StringInfo *info = m_mapStringInfo;

	for ( Int i = 0; i < m_mapTextCount; i++ )
	{
		lut->info = info;
		lut->label = &info->label;
		lut++;
		info++;
	}

	qsort( m_mapStringLUT, m_mapTextCount, sizeof(StringLookUp), compareLUT  );

	correctRussianMapTexts();
#if RTS_TEST_SYNC_CHECK
	dumpTexts();
#endif
}

//============================================================================
// GameTextManager::parseMapStringFile
//============================================================================

Bool GameTextManager::parseMapStringFile( const char *filename )
{
	Int listCount = 0;
	Bool ok = TRUE;

	File *file;

	file = TheFileSystem->openFile(filename, File::READ | File::TEXT);
	if ( file == nullptr )
	{
		return FALSE;
	}

	while( ok )
	{
		Int len;
		if( !readLine( m_buffer, MAX_UITEXT_LENGTH, file ))
		{
			break;
		}

		removeLeadingAndTrailing ( m_buffer );

		if( ( *(unsigned short *)m_buffer == 0x2F2F) || !m_buffer[0])			//	0x2F2F is Hex for //
			continue;

		// make sure label is unique

		for ( Int i = 0; i < listCount; i++ )
		{
			if ( stricmp ( m_mapStringInfo[i].label.str(), m_buffer ) == 0)
			{
				DEBUG_CRASH ( ("String label '%s' multiply defined!", m_buffer ));
			}
		}

		m_mapStringInfo[listCount].label = m_buffer;
		len = strlen ( m_buffer );


		if ( len > m_maxLabelLen )
		{
			m_maxLabelLen = len;
		}

		Bool readString = FALSE;
		while( ok )
		{
			if (!readLine ( m_buffer, sizeof(m_buffer)-1, file ))
			{
				DEBUG_CRASH (("Unexpected end of string file"));
				ok = FALSE;
				goto quit;
			}

			removeLeadingAndTrailing ( m_buffer );

			if( m_buffer[0] == '"' )
			{
				len = strlen(m_buffer);
				m_buffer[ len ] = '\n';
				m_buffer[ len+1] = 0;
				readToEndOfQuote( file, &m_buffer[1], m_buffer2, m_buffer3, MAX_UITEXT_LENGTH );


				if ( readString )
				{
					// only one string per label allowed
						DEBUG_CRASH ( ("String label '%s' has more than one string defined!", m_stringInfo[listCount].label.str()));
				}
				else
				{
					// Copy string into new home
					translateCopy( m_tbuffer, m_buffer2 );
					stripSpaces ( m_tbuffer );

					UnicodeString text = UnicodeString(m_tbuffer);
					if (TheLanguageFilter)
						TheLanguageFilter->filterLine(text);

					m_mapStringInfo[listCount].text = text;
					m_mapStringInfo[listCount].speech = m_buffer3;
					readString = TRUE;
				}
			}
			else if ( stricmp ( m_buffer, "END" ) == 0)
			{
				break;
			}
		}

		listCount++;
	}

quit:

	file->close();
	file = nullptr;

	return ok;
}

//============================================================================
// *GameTextManager::fetch
//============================================================================

UnicodeString GameTextManager::fetch( const Char *label, Bool *exists )
{
	DEBUG_ASSERTCRASH ( m_initialized, ("String Manager has not been m_initialized") );

	if( m_stringInfo == nullptr )
	{
		if( exists )
			*exists = FALSE;
		return m_failed;
	}

	StringLookUp *lookUp;
	StringLookUp key;
	AsciiString lb;
	lb = label;
	key.info = nullptr;
	key.label = &lb;

	lookUp = (StringLookUp *) bsearch( &key, (void*) m_stringLUT, m_textCount, sizeof(StringLookUp), compareLUT );

	if ( lookUp == nullptr && m_mapStringLUT && m_mapTextCount )
	{
		lookUp = (StringLookUp *) bsearch( &key, (void*) m_mapStringLUT, m_mapTextCount, sizeof(StringLookUp), compareLUT );
	}

	if( lookUp == nullptr )
	{
		if (m_russianAdditions)
		{
			for (size_t i = 0; i < ARRAY_SIZE(s_russianTextFixes); ++i)
			{
				if (s_russianTextFixes[i].wrong == nullptr && stricmp(label, s_russianTextFixes[i].label) == 0)
				{
					if( exists )
						*exists = TRUE;
					return UnicodeString(s_russianTextFixes[i].right);
				}
			}
		}

		// string not found
		if( exists )
			*exists = FALSE;

		// See if we already have the missing string
		UnicodeString missingString;
		missingString.format(L"MISSING: '%hs'", label);

		NoString *noString = m_noStringList;

		while ( noString )
		{
			if (noString->text == missingString)
				return missingString;

			noString = noString->next;
		}

		//DEBUG_LOG(("*** MISSING:'%s' ***", label));
		// Remember file could have been altered at this point.
		noString = NEW NoString;
		noString->text = missingString;
		noString->next = m_noStringList;
		m_noStringList = noString;
		return noString->text;
	}
	if( exists )
		*exists = TRUE;
	return lookUp->info->text;
}

//============================================================================
// *GameTextManager::fetch
//============================================================================

UnicodeString GameTextManager::fetch( AsciiString label, Bool *exists )
{
	return fetch(label.str(), exists);
}

//============================================================================
// *GameTextManager::fetchFormat
//============================================================================

UnicodeString GameTextManager::fetchFormat( const Char *label, ... )
{
	Bool exists;
	UnicodeString str = fetch(label, &exists);
	if (exists)
	{
		UnicodeString strFormat;

		va_list args;
		va_start(args, label);
		strFormat.format_va(str.str(), args);
		va_end(args);

		str = strFormat;
	}
	return str;
}

//============================================================================
// GameTextManager::fetchOrSubstitute
//============================================================================

UnicodeString GameTextManager::fetchOrSubstitute( const Char *label, const WideChar *substituteText )
{
	Bool exists;
	UnicodeString str = fetch(label, &exists);
	if (!exists)
		str = substituteText;
	return str;
}

//============================================================================
// GameTextManager::fetchOrSubstituteFormat
//============================================================================

UnicodeString GameTextManager::fetchOrSubstituteFormat( const Char *label, const WideChar *substituteFormat, ... )
{
	va_list args;
	va_start(args, substituteFormat);
	UnicodeString str = fetchOrSubstituteFormatVA(label, substituteFormat, args);
	va_end(args);

	return str;
}

//============================================================================
// GameTextManager::fetchOrSubstituteFormatVA
//============================================================================

UnicodeString GameTextManager::fetchOrSubstituteFormatVA( const Char *label, const WideChar *substituteFormat, va_list args )
{
	Bool exists;
	UnicodeString str = fetch(label, &exists);
	if (exists)
	{
		UnicodeString strFormat;
		strFormat.format_va(strFormat.str(), args);
		str = strFormat;
	}
	else
	{
		str.format_va(substituteFormat, args);
	}

	return str;
}

//============================================================================
// GameTextManager::getStringsWithLabelPrefix
//============================================================================

AsciiStringVec& GameTextManager::getStringsWithLabelPrefix(AsciiString label)
{
	m_asciiStringVec.clear();
	if (m_stringLUT) {
		for (int i = 0; i < m_textCount; ++i) {
			if (strstr(m_stringLUT[i].label->str(), label.str()) == m_stringLUT[i].label->str()) {
				m_asciiStringVec.push_back(*m_stringLUT[i].label);
			}
		}
	}
	if (m_mapStringLUT) {
		for (int i = 0; i < m_mapTextCount; ++i) {
			if (strstr(m_mapStringLUT[i].label->str(), label.str()) == m_mapStringLUT[i].label->str()) {
				m_asciiStringVec.push_back(*m_mapStringLUT[i].label);
			}
		}
	}
	return m_asciiStringVec;
}

//============================================================================
// GameTextManager::readLine
//============================================================================

Bool	GameTextManager::readLine( char *buffer, Int max, File *file )
{
	Bool ok = FALSE;

	while ( max && file->read( buffer, 1 ) == 1 )
	{
		ok = TRUE;

		if ( *buffer == '\n' )
		{
			break;
		}

		buffer++;
		max--;
	}

	*buffer = 0;

	return ok;
}

//============================================================================
// GameTextManager::readChar
//============================================================================

Char	GameTextManager::readChar( File *file )
{
	Char ch;

	if ( file->read( &ch, 1 ) == 1 )
	{
		return ch;
	}

	return 0;
}

//============================================================================
// compareLUT
//============================================================================

static int __cdecl compareLUT ( const void *i1,  const void*i2)
{
	StringLookUp *lut1 = (StringLookUp*) i1;
	StringLookUp *lut2 = (StringLookUp*) i2;

	return stricmp( lut1->label->str(), lut2->label->str());
}
