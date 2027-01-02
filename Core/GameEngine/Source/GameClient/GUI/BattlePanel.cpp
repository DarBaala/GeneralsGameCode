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

#include "GameClient/BattlePanel.h"

#include "Common/BuildAssistant.h"
#include "Common/Energy.h"
#include "Common/ModuleFactory.h"
#include "Common/Money.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/ProductionPrerequisite.h"
#include "Common/Science.h"
#include "Common/SpecialPower.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "GameClient/BattlePoints.h"
#include "GameClient/BattleSigns.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/Drawable.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/HotKey.h"
#include "GameClient/Image.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/CommandSetUpgrade.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/RankInfo.h"

#include <algorithm>
#include <map>
#include <vector>

using MenuStyle::Page;

namespace BattlePanel
{

// Measures in units of the page, from the left edge. Heights count from the lower edge, 1080 is the lower edge.
static const Real MARGIN = 24.0f;
static const Real MAP_TOP = 756.0f;
static const Real MAP_SIZE = 300.0f;
static const Real COLUMN_X = 325.0f;
static const Real COLUMN_WIDTH = 47.0f;
static const Real SMALL_HEIGHT = 50.0f;
static const Real PANEL_X = 372.0f;
static const Real BAR_TOP = 826.0f;
static const Real BAR_TOP_LOW = 994.0f;	///< the bar as the line at the lower edge
static const Real BAR_HEIGHT = 62.0f;
static const Real BLOCK_TOP = 888.0f;
static const Real BOTTOM = 1056.0f;
static const Real PADDING = 20.0f;
static const Real CONTENT_TOP = BLOCK_TOP + PADDING;
static const Real CONTENT_HEIGHT = 128.0f;
static const Real PORTRAIT_WIDTH = 156.0f;
static const Real CELL_WIDTH = 56.0f;
static const Real CELL_HEIGHT = 40.0f;
static const Real CELL_GAP = 4.0f;
static const Real COMMAND_HEIGHT = 61.0f;
static const Real COMMAND_GAP = 6.0f;
static const Real COLUMN_GAP = 17.0f;		///< with the line that stands for columns without a button
static const Real POWER_NAME_GAP = 10.0f;
static const Real POWER_NAME_MIN = 112.0f;	///< less is no room for a name
static const Real POWER_NAME_MAX = 176.0f;
static const Real CARD_WIDTH = 380.0f;	///< kept free beside the buttons for the card about missing powers
static const Real CARD_WIDTH_NARROW = 340.0f;	///< the same in the narrow panel
static const Real CARD_PICTURE_WIDTH = 128.0f;
static const Real CARD_PICTURE_HEIGHT = 105.0f;
static const Real SWITCH_NAME_WIDTH = 200.0f;
static const Real POINTS_WIDTH = 204.0f;
static const Real EMBLEM_SIZE = 124.0f;
static const Real SHORTCUT_WIDTH = 75.0f;
static const Real SHORTCUT_HEIGHT = 60.0f;
static const Real SHORTCUT_STEP = 68.0f;
static const Real DESCRIPTION_WIDTH = 460.0f;
static const Real REQUIREMENT_GAP = 6.0f;
static const Real OLD_PANEL_TOP = 0.69f;	///< part of the height: where the metal panel of the layout file ends, with a small gap

static const Color PLATE = (Color)0xE6060C14;
static const Color EDGE = (Color)0x33FFFFFF;
static const Color THIN = (Color)0x21FFFFFF;
static const Color PLACE = (Color)0x0BFFFFFF;		///< an empty place
static const Color SLOT = (Color)0x16FFFFFF;		///< an empty place of the queue
static const Color BAR_EMPTY = (Color)0x2BFFFFFF;
static const Color SOFT = (Color)0xFF93A4B3;
static const Color SIGN_COLOR = (Color)0xFFDFE7EE;
static const Color SIGN_OFF = (Color)0xFF5D6B79;
static const Color STAR_OFF = (Color)0xFF43515F;
static const Color GREEN = (Color)0xFF5FD067;
static const Color GREEN_TEXT = (Color)0xFFB5E3B8;
static const Color RED = (Color)0xFFFF5B45;
static const Color DISC = (Color)0xFF0A121B;

enum { MAX_COMMANDS = MAX_COMMANDS_PER_SET, MAX_PLAYER_BUTTONS = 8 };

static MenuText::Id getForm(Int count, MenuText::Id one, MenuText::Id few, MenuText::Id many);

namespace
{

//-------------------------------------------------------------------------------------------------
// The windows
//-------------------------------------------------------------------------------------------------
enum WindowId
{
	W_PARENT, W_BACK, W_FRONT, W_CENTER, W_MAP, W_EXPERIENCE, W_EXPERIENCE_FRAME, W_LEFT, W_QUEUE, W_UNIT, W_PORTRAIT,
	W_ATTACK, W_OPTIONS, W_WORKER, W_BEACON, W_CHAT, W_FOLD,
	W_POINTS, W_MONEY, W_ENERGY, W_CLOCK,
	W_COMMANDS,
	W_BEACONS, W_BEACON_DELETE, W_BEACON_TEXT, W_BEACON_LABEL, W_BEACON_CLEAR,
	W_BUILDING, W_BUILDING_CANCEL, W_BUILDING_TEXT,
	W_TIMER, W_TIMER_BUTTON, W_TIMER_BAR, W_TIMER_TEXT,
	W_PLAYERS, W_PLAYER, W_PLAYER_PORTRAIT, W_PLAYER_FLAG, W_PLAYER_BACK, W_PLAYER_NAME,
	W_LABEL_BUILDINGS, W_LABEL_UNITS, W_LABEL_LOST, W_LABEL_KILLED,
	W_COUNT_BUILDINGS, W_COUNT_UNITS, W_COUNT_LOST, W_COUNT_KILLED,
	WINDOW_COUNT
};

const char *const s_names[WINDOW_COUNT] =
{
	"ControlBarParent", "BackgroundMarker", "ForegroundMarker", "CenterBackground", "LeftHUD", "GeneralsExp", "ExpBarForeground",
	"RightHUD", "ProductionQueueWindow", "WinUnitSelected", "CameoWindow",
	"WinUAttack", "ButtonOptions", "ButtonIdleWorker", "ButtonPlaceBeacon", "PopupCommunicator", "ButtonLarge",
	"ButtonGeneral", "MoneyDisplay", "PowerWindow", "Clock",
	"CommandWindow",
	"BeaconWindow", "ButtonDeleteBeacon", "EditBeaconText", "StaticTextBeaconLabel", "ButtonClearBeaconText",
	"UnderConstructionWindow", "ButtonCancelConstruction", "UnderConstructionDesc",
	"OCLTimerWindow", "OCLTimerSellButton", "OCLTimerProgressBar", "OCLTimerStaticText",
	"ObserverPlayerListWindow", "ObserverPlayerInfoWindow", "WinGeneralPortrait", "WinFlag", "ButtonCancel", "StaticTextPlayerName",
	"StaticTextObsBuildings", "StaticTextObsUnits", "StaticTextObsUnitsLost", "StaticTextObsUnitsKilled",
	"StaticTextNumberOfBuildings", "StaticTextNumberOfUnits", "StaticTextNumberOfUnitsLost", "StaticTextNumberOfUnitsKilled",
};

struct Saved
{
	GameWindow *window;
	ICoord2D position;
	ICoord2D size;
	GameWinDrawFunc draw;
	GameFont *font;
};

enum { BLOCKER_COUNT = 3 };

GameWindow *s_windows[WINDOW_COUNT];
GameWindow *s_blockers[BLOCKER_COUNT];	///< the windows without a name that keep clicks from the ground behind the panel
GameWindow *s_commands[MAX_COMMANDS];
GameWindow *s_queue[MAX_BUILD_QUEUE_BUTTONS];
GameWindow *s_upgrades[MAX_RIGHT_HUD_UPGRADE_CAMEOS];
GameWindow *s_players[MAX_PLAYER_BUTTONS];
GameWindow *s_playerTexts[MAX_PLAYER_BUTTONS];
std::vector<Saved> s_saved;
std::vector<Saved> s_savedShortcuts;
GameWindow *s_opener = nullptr;					///< brings the panel back after the key has hidden it
Bool s_isOn = FALSE;
Bool s_isPutAway = FALSE;
Int s_slots = 14;												///< places for commands: 14, in Contra 18
Bool s_openerHilited = FALSE;

enum Content { NOTHING, COMMANDS, BEACON, BUILDING, TIMER, PLAYERS, PLAYER };

/// Invisible objects of a mod that are only selected for their effect or for their commands.
enum Helper { NO_HELPER, POWERS, SWITCH };

/// What the places of the windows depend on. They are only moved when it changes.
struct Arrangement
{
	Int width, height;
	Bool low;
	Content content;
	UnsignedInt commands;	///< a bit for each visible button, or for each player
	UnsignedInt upgrades;
	Bool watchedUnit;			///< the picture of the selected thing beside the players
	Helper helper;
	Bool powerCard;				///< about bought powers that have no button

	Bool isWatching() const { return content == PLAYERS || content == PLAYER; }

	Bool operator==(const Arrangement &other) const
	{
		return width == other.width && height == other.height && low == other.low && content == other.content
			&& commands == other.commands && upgrades == other.upgrades && watchedUnit == other.watchedUnit
			&& helper == other.helper && powerCard == other.powerCard;
	}
};
Arrangement s_arrangement;
Real s_divider = 0.0f;								///< between the selected thing and its commands
std::vector<Real> s_columnLines;			///< x of the lines that stand for columns without a button
Real s_wordsX = 0.0f;									///< the words begin right of the picture and the small cells
Real s_powerNameWidth = 0.0f;					///< of the names beside the powers of a helper, 0 without room for them
Real s_powerCardX = 0.0f;

GameWindow *find(const char *name)
{
	AsciiString full;
	full.format("ControlBar.wnd:%s", name);
	return TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(full));
}

GameWindow *findNumbered(const char *format, Int number)
{
	AsciiString name;
	name.format(format, number);
	return find(name.str());
}

void save(std::vector<Saved> &list, GameWindow *window)
{
	if (window == nullptr)
		return;
	Saved saved;
	saved.window = window;
	window->winGetPosition(&saved.position.x, &saved.position.y);
	window->winGetSize(&saved.size.x, &saved.size.y);
	saved.draw = window->winGetDrawFunc();
	saved.font = window->winGetFont();
	list.push_back(saved);
}

void restore(std::vector<Saved> &list)
{
	for (size_t i = 0; i < list.size(); ++i)
	{
		const Saved &saved = list[i];
		saved.window->winSetDrawFunc(saved.draw);
		if (saved.window->winGetFont() != saved.font)
			saved.window->winSetFont(saved.font);
		saved.window->winSetSize(saved.size.x, saved.size.y);
		saved.window->winSetPosition(saved.position.x, saved.position.y);
	}
	list.clear();
}

void setDraw(GameWindow *window, GameWinDrawFunc draw)
{
	if (window != nullptr)
		window->winSetDrawFunc(draw);
}

Bool isShown(GameWindow *window)
{
	return window != nullptr && !window->winIsHidden();
}

//-------------------------------------------------------------------------------------------------
// The page: the panel and its margins always fit into the width
//-------------------------------------------------------------------------------------------------
Real getHalf()
{
	return s_slots > 14 ? 646.0f : 568.0f;
}

Real getRight()
{
	return PANEL_X + 2.0f * getHalf();
}

}	// namespace

Real getLeftEdge()
{
	return PANEL_X;
}

Real getRightEdge()
{
	return getRight();
}

Real getAxis()
{
	return PANEL_X + getHalf();
}

Real getOldDescriptionEnd()
{
	return MARGIN + DESCRIPTION_WIDTH;
}

Real getTopEdge()
{
	return MAP_TOP + getPage().height() - 1080.0f;
}

MenuStyle::Page getPage()
{
	return Page(0.0f, getRight() + MARGIN);
}

void saveWindow(GameWindow *window)
{
	save(s_saved, window);
}

namespace
{

/// A height counted from the lower edge.
Real down(const Page &page, Real y)
{
	return y + page.height() - 1080.0f;
}

Bool isLow()
{
	return TheControlBar->getControlBarStage() == CONTROL_BAR_STAGE_LOW;
}

Real getCommandWidth()
{
	return s_slots > 14 ? 62.0f : 70.0f;
}

/// Not on the screen, but not hidden: the control bar hides and shows its windows itself.
void park(const Page &page, GameWindow *window)
{
	page.place(window, 0.0f, page.height() + 40.0f, 10.0f, 10.0f);
}

//-------------------------------------------------------------------------------------------------
// Pictures
//-------------------------------------------------------------------------------------------------

/// The middle of the picture in the proportions of its place.
typedef std::map<std::pair<const Image *, Int>, Image *> CutMap;
CutMap s_cutImages;

const Image *getCutImage(const Image *image, Int width, Int height)
{
	if (image == nullptr || width <= 0 || height <= 0 || image->getImageWidth() <= 0 || image->getImageHeight() <= 0)
		return image;
	const std::pair<const Image *, Int> key(image, width * 200 / height);
	const CutMap::const_iterator found = s_cutImages.find(key);
	if (found != s_cutImages.end())
		return found->second;

	const Real ratio = (Real)width / (Real)height;
	const Real own = (Real)image->getImageWidth() / (Real)image->getImageHeight();
	Real cutX = own > ratio ? (1.0f - ratio / own) * 0.5f : 0.0f;
	Real cutY = own < ratio ? (1.0f - own / ratio) * 0.5f : 0.0f;
	if (BitIsSet(image->getStatus(), IMAGE_STATUS_ROTATED_90_CLOCKWISE))
	{
		const Real turned = cutX;
		cutX = cutY;
		cutY = turned;
	}
	Region2D uv = *image->getUV();
	const Real uvWidth = uv.hi.x - uv.lo.x;
	const Real uvHeight = uv.hi.y - uv.lo.y;
	uv.lo.x += uvWidth * cutX;
	uv.hi.x -= uvWidth * cutX;
	uv.lo.y += uvHeight * cutY;
	uv.hi.y -= uvHeight * cutY;

	Image *cut = newInstance(Image);
	cut->setName(image->getName());
	cut->setFilename(image->getFilename());
	cut->setTextureWidth(image->getTextureSize()->x);
	cut->setTextureHeight(image->getTextureSize()->y);
	ICoord2D size = *image->getImageSize();
	cut->setImageSize(&size);
	cut->setUV(&uv);
	cut->setStatus(image->getStatus());
	cut->setRawTextureData(const_cast<void *>(image->getRawTextureData()));
	s_cutImages[key] = cut;
	return cut;
}

struct Box
{
	Int x, y, width, height;
};

Box getBox(GameWindow *window)
{
	Box box;
	window->winGetScreenPosition(&box.x, &box.y);
	window->winGetSize(&box.width, &box.height);
	return box;
}

void drawPicture(const Image *image, const Box &box, Color color, Bool gray)
{
	if (image != nullptr)
		TheDisplay->drawImage(getCutImage(image, box.width, box.height), box.x, box.y, box.x + box.width, box.y + box.height, color,
			gray ? Display::DRAW_IMAGE_GRAYSCALE : Display::DRAW_IMAGE_ALPHA);
	if (image != nullptr && gray)	// the gray mode takes no color
		TheDisplay->drawFillRect(box.x, box.y, box.width, box.height, (Color)0x85060C14);
}

void drawFrame(const Box &box, Int thickness, Color color)
{
	TheDisplay->drawFillRect(box.x, box.y, box.width, thickness, color);
	TheDisplay->drawFillRect(box.x, box.y + box.height - thickness, box.width, thickness, color);
	TheDisplay->drawFillRect(box.x, box.y + thickness, thickness, box.height - 2 * thickness, color);
	TheDisplay->drawFillRect(box.x + box.width - thickness, box.y + thickness, thickness, box.height - 2 * thickness, color);
}

/// From the pixels of a window to the units of the page.
Real toUnits(const Page &page, Int pixels)
{
	return (Real)pixels / (Real)TheDisplay->getHeight() * page.height();
}

//-------------------------------------------------------------------------------------------------
// Words and numbers
//-------------------------------------------------------------------------------------------------
UnicodeString makeText(Int number)
{
	UnicodeString text;
	text.format(L"%d", number);
	return text;
}

}	// namespace

/// 12345 becomes 12 345.
UnicodeString makeAmount(UnsignedInt amount)
{
	UnicodeString digits;
	digits.format(L"%u", amount);
	UnicodeString text;
	const Int length = digits.getLength();
	for (Int i = 0; i < length; ++i)
	{
		if (i > 0 && (length - i) % 3 == 0)
			text.concat((WideChar)0x00A0);
		text.concat(digits.getCharAt(i));
	}
	return text;
}

namespace
{

/// A long name gets smaller before it is cut.
Real fitText(const Page &page, const UnicodeString &text, Real x, Real y, Real width, Real height, Real size, MenuStyle::Weight weight, Color color)
{
	Real fitting = size;
	while (fitting > size * 0.78f && page.textWidth(text, fitting, weight) > width)
		fitting -= 1.0f;
	return page.text(text, x, y, width, height, fitting, weight, color);
}

/// The name of a unit or a building. TheSuperHackers @bugfix DarBaala 02/01/2027 Long names ended with three dots although there was room
/// for a second line. Returns the height.
Real drawFullName(const Page &page, const UnicodeString &name, Real x, Real y, Real width, Real room)
{
	const MenuStyle::FittedName fitted = page.fitName(name, width, 26.0f, room, 20.0f, 15.0f, 14.0f, MenuStyle::SEMIBOLD);
	page.drawName(fitted, x, y, width, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
	return fitted.height;
}

}	// namespace

/// The label of a button without the mark of its key.
UnicodeString withoutKey(const UnicodeString &label)
{
	UnicodeString text;
	for (Int i = 0; i < label.getLength(); ++i)
	{
		if (label.getCharAt(i) != L'&')
			text.concat(label.getCharAt(i));
	}
	return text;
}

namespace
{

struct Key
{
	AsciiString label;
	UnicodeString letter;
	UnicodeString name;
};
typedef std::map<const CommandButton *, Key> KeyMap;
KeyMap s_keys;

/// The label of a button alone, without a key in brackets and without a full stop at its end.
UnicodeString getPlainName(const UnicodeString &label)
{
	UnicodeString name;
	for (Int i = 0; i < label.getLength(); ++i)
	{
		const WideChar letter = label.getCharAt(i);
		if ((letter == L'(' || letter == L'[') && i + 1 < label.getLength() && label.getCharAt(i + 1) == L'&')
			break;
		if (letter != L'&')
			name.concat(letter);
	}
	while (!name.isEmpty() && (name.getCharAt(name.getLength() - 1) == L' ' || name.getCharAt(name.getLength() - 1) == L'.'))
		name.truncateTo(name.getLength() - 1);
	return name;
}

/// The name of this button and the letter that presses it, from the text of the game.
const Key &getKey(const CommandButton *command)
{
	Key &key = s_keys[command];
	if (key.label != command->getTextLabel())	// the label of a power changes with its level
	{
		key.label = command->getTextLabel();
		key.letter.clear();
		const UnicodeString text = TheGameText->fetch(key.label);
		key.name = getPlainName(text);
		for (Int i = 0; i + 1 < text.getLength(); ++i)
		{
			if (text.getCharAt(i) == L'&')
			{
				key.letter.concat((WideChar)towupper(text.getCharAt(i + 1)));
				break;
			}
		}
	}
	return key;
}

typedef std::map<const ThingTemplate *, UnicodeString> DescriptionMap;
DescriptionMap s_descriptions;

/// What the button that builds this thing says about it.
const UnicodeString &getDescription(const ThingTemplate *thing)
{
	const DescriptionMap::const_iterator found = s_descriptions.find(thing);
	if (found != s_descriptions.end())
		return found->second;
	UnicodeString text;
	for (const CommandButton *button = TheControlBar->getCommandButtons(); button != nullptr && text.isEmpty(); button = button->getNext())
	{
		const GUICommandType type = button->getCommandType();
		if ((type == GUI_COMMAND_UNIT_BUILD || type == GUI_COMMAND_DOZER_CONSTRUCT) && button->getThingTemplate() != nullptr
			&& button->getThingTemplate()->isEquivalentTo(thing) && button->getDescriptionLabel().isNotEmpty())
			text = TheGameText->fetch(button->getDescriptionLabel());
	}
	UnicodeString &stored = s_descriptions[thing];
	stored = text;
	return stored;
}

struct SwitchWords
{
	UnicodeString name;
	UnicodeString text;
};
typedef std::map<const ThingTemplate *, SwitchWords> SwitchMap;
SwitchMap s_switches;

/// What the button that selects this helper says about it.
const SwitchWords &getSwitchWords(const ThingTemplate *thing)
{
	const SwitchMap::const_iterator found = s_switches.find(thing);
	if (found != s_switches.end())
		return found->second;
	SwitchWords &words = s_switches[thing];
	for (const CommandButton *button = TheControlBar->getCommandButtons(); button != nullptr; button = button->getNext())
	{
		if (button->getCommandType() != GUI_COMMAND_SELECT_ALL_UNITS_OF_TYPE || button->getThingTemplate() == nullptr || !button->getThingTemplate()->isEquivalentTo(thing))
			continue;
		if (button->getTextLabel().isNotEmpty())
			words.name = getPlainName(TheGameText->fetch(button->getTextLabel()));
		if (button->getDescriptionLabel().isNotEmpty())
			words.text = TheGameText->fetch(button->getDescriptionLabel());
		break;
	}
	return words;
}

//-------------------------------------------------------------------------------------------------
// What is selected
//-------------------------------------------------------------------------------------------------
struct Selection
{
	Int count;
	Object *object;					///< one of them
	Bool mixed;							///< of different kinds
	Real health, maxHealth;
};

Selection getSelection()
{
	Selection selection;
	selection.count = 0;
	selection.object = nullptr;
	selection.mixed = FALSE;
	selection.health = selection.maxHealth = 0.0f;
	const Drawable *single = TheGameClient->findDrawableByID(TheInGameUI->getSoloNexusSelectedDrawableID());
	const DrawableList *drawables = TheInGameUI->getAllSelectedDrawables();
	for (DrawableListCIt it = drawables->begin(); it != drawables->end(); ++it)
	{
		const Drawable *drawable = *it;
		Object *object = drawable != nullptr ? (*it)->getObject() : nullptr;
		if (object == nullptr)
			continue;
		// a mob is one thing for the player: its middle stands for all
		if (single != nullptr ? drawable != single : object->isKindOf(KINDOF_IGNORED_IN_GUI))
			continue;
		++selection.count;
		if (selection.object == nullptr)
			selection.object = object;
		else if (!object->getTemplate()->isEquivalentTo(selection.object->getTemplate()))
			selection.mixed = TRUE;
		const BodyModuleInterface *body = object->getBodyModule();
		if (body != nullptr)
		{
			selection.health += body->getHealth();
			selection.maxHealth += body->getMaxHealth();
		}
	}
	return selection;
}

/// A mod gives a general an object that nobody can see, click or attack. A button of the powers selects it, and its commands are
/// the powers. All units that merely cannot be selected miss at least one of these properties.
Helper getHelper(const Selection &selection)
{
	const Object *object = selection.object;
	if (object == nullptr || selection.mixed || !object->isKindOf(KINDOF_NO_SELECT) || !object->isKindOf(KINDOF_UNATTACKABLE)
		|| !object->isKindOf(KINDOF_CLICK_THROUGH) || !object->isKindOf(KINDOF_DRONE))
		return NO_HELPER;
	return object->getCommandSetString().isNotEmpty() ? POWERS : SWITCH;
}

/// The card on the page of the powers: which unit or building the powers without a button need, and where it comes from.
struct PowerCard
{
	enum State { NOTHING, WORDS, NEEDED, UNDER_WAY };		///< WORDS: they cannot be used, and nothing that can be built helps
	enum MakerState { MAKER_GONE, MAKER_SOON, MAKER_READY };

	State state;
	const ThingTemplate *thing;
	const Image *image;						///< null: a card without a picture
	const ThingTemplate *maker;		///< builds the thing, null when nobody is known
	MakerState makerState;
	Int cost, seconds, percent;
	UnicodeString others;					///< the names of the other things
	Bool needsAll;								///< the others are needed too, not instead
};
PowerCard s_powerCard = { PowerCard::NOTHING };

typedef std::vector<const ThingTemplate *> ThingList;
/// A build button that the player of the open page can come to.
struct Offer
{
	const ThingTemplate *maker;
	const CommandButton *button;
};
ThingList s_buildable;														///< what this player can build, empty while the page is closed
std::vector<Offer> s_offers;											///< the same with the makers
std::map<Int, ThingList> s_powerCarriers;					///< for each type of power, looked up once while the page is open
Int s_carriedPowers = -1;	///< a bit for each button of the open page whose power something on the field carries, -1 while it is closed

void closePowerCard()
{
	s_powerCard.state = PowerCard::NOTHING;
	s_powerCard.others.clear();
	s_buildable.clear();	// the next match may have other rules
	s_offers.clear();
	s_powerCarriers.clear();
	s_carriedPowers = -1;
}

void addBuildable(const ThingTemplate *maker, const AsciiString &setName)
{
	const CommandSet *set = setName.isNotEmpty() ? TheControlBar->findCommandSet(setName) : nullptr;
	for (Int i = 0; set != nullptr && i < MAX_COMMANDS_PER_SET; ++i)
	{
		const CommandButton *command = set->getCommandButton(i);
		if (command == nullptr || BitIsSet(command->getOptions(), SCRIPT_ONLY)
			|| (command->getCommandType() != GUI_COMMAND_UNIT_BUILD && command->getCommandType() != GUI_COMMAND_DOZER_CONSTRUCT))
			continue;
		const ThingTemplate *thing = command->getThingTemplate();
		if (thing == nullptr || thing->getBuildable() == BSTATUS_NO || thing->getBuildable() == BSTATUS_ONLY_BY_AI)
			continue;
		const Offer offer = { maker, command };
		s_offers.push_back(offer);
		if (std::find(s_buildable.begin(), s_buildable.end(), thing) == s_buildable.end())
			s_buildable.push_back(thing);
	}
}

void addBuildable(const ThingTemplate *maker)
{
	if (maker == nullptr)
		return;
	addBuildable(maker, maker->friend_getCommandSetString());
	const ModuleInfo &modules = maker->getBehaviorModuleInfo();
	for (Int i = 0; i < modules.getCount(); ++i)
	{
		if (modules.getNthName(i).compareNoCase("CommandSetUpgrade") != 0)
			continue;
		const CommandSetUpgradeModuleData *data = static_cast<const CommandSetUpgradeModuleData *>(modules.getNthData(i));
		addBuildable(maker, data->m_newCommandSet);
		addBuildable(maker, data->m_newCommandSetAlt);
	}
}

/// Follows the build buttons from the first building and the first units of this general to everything that they lead to.
void findBuildable(const Player *player)
{
	s_buildable.clear();
	const PlayerTemplate *side = player->getPlayerTemplate();
	if (side == nullptr)
		return;
	if (side->getStartingBuilding().isNotEmpty())
		addBuildable(TheThingFactory->findTemplate(side->getStartingBuilding()));
	for (Int i = 0; i < MAX_MP_STARTING_UNITS; ++i)
	{
		if (side->getStartingUnit(i).isNotEmpty())
			addBuildable(TheThingFactory->findTemplate(side->getStartingUnit(i)));
	}
	for (size_t i = 0; i < s_buildable.size(); ++i)	// the list grows on the way
		addBuildable(s_buildable[i]);
}

Bool hasPower(const ThingTemplate *thing, SpecialPowerType type)
{
	const ModuleInfo &modules = thing->getBehaviorModuleInfo();
	for (Int i = 0; i < modules.getCount(); ++i)
	{
		if ((TheModuleFactory->findModuleInterfaceMask(modules.getNthName(i), MODULETYPE_BEHAVIOR) & MODULEINTERFACE_SPECIAL_POWER) == 0)
			continue;
		const SpecialPowerModuleData *data = static_cast<const SpecialPowerModuleData *>(modules.getNthData(i));
		if (data->m_specialPowerTemplate != nullptr && data->m_specialPowerTemplate->getSpecialPowerType() == type && !data->m_scriptedSpecialPowerOnly)
			return TRUE;
	}
	return FALSE;
}

Bool contains(const ThingList &list, const ThingTemplate *thing)
{
	for (size_t i = 0; i < list.size(); ++i)
	{
		if (thing->isEquivalentTo(list[i]))
			return TRUE;
	}
	return FALSE;
}

/// What the player of the open page can build and what carries this power then.
const ThingList &getCarriers(SpecialPowerType type)
{
	const std::map<Int, ThingList>::const_iterator found = s_powerCarriers.find(type);
	if (found != s_powerCarriers.end())
		return found->second;
	ThingList &carriers = s_powerCarriers[type];
	for (size_t i = 0; i < s_buildable.size(); ++i)
	{
		if (hasPower(s_buildable[i], type))
			carriers.push_back(s_buildable[i]);
	}
	return carriers;
}

/// Not one of the powers that this general has from the first second, or that come with a rank.
Bool isBought(const Player *player, ScienceType science)
{
	if (science == SCIENCE_INVALID || !player->hasScience(science) || TheScienceStore->getSciencePurchaseCost(science) <= 0)
		return FALSE;
	const PlayerTemplate *side = player->getPlayerTemplate();
	if (side == nullptr)
		return TRUE;
	const ScienceVec &own = side->getIntrinsicSciences();
	return std::find(own.begin(), own.end(), science) == own.end();
}

/// What there is on the field of the things that the card is about.
struct FieldSearch
{
	const ThingList *wanted;
	const ThingTemplate *underWay;	///< one of the wanted things that is being built or waits in a queue
	Int percent;
	std::vector<PowerCard::MakerState> makers;	///< for each of s_offers
};

void searchField(Object *object, void *userData)
{
	FieldSearch &search = *(FieldSearch *)userData;
	if (object->isEffectivelyDead() || object->testStatus(OBJECT_STATUS_SOLD))
		return;
	const ThingTemplate *thing = object->getTemplate();
	const Bool isReady = !object->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION);
	for (size_t i = 0; i < s_offers.size(); ++i)
	{
		if (search.makers[i] != PowerCard::MAKER_READY && contains(*search.wanted, s_offers[i].button->getThingTemplate()) && thing->isEquivalentTo(s_offers[i].maker))
			search.makers[i] = isReady ? PowerCard::MAKER_READY : PowerCard::MAKER_SOON;
	}
	if (!isReady)
	{
		const Int percent = (Int)object->getConstructionPercent();
		if (contains(*search.wanted, thing) && (search.underWay == nullptr || percent > search.percent))
		{
			search.underWay = thing;
			search.percent = percent;
		}
		return;
	}
	const ProductionUpdateInterface *production = object->getProductionUpdateInterface();
	for (const ProductionEntry *entry = production != nullptr ? production->firstProduction() : nullptr; entry != nullptr; entry = production->nextProduction(entry))
	{
		if (entry->getProductionType() != PRODUCTION_UNIT)
			continue;	// an upgrade lies in the same place of the entry and is not a thing
		const Int percent = (Int)entry->getPercentComplete();
		if (entry->getProductionObject() != nullptr && contains(*search.wanted, entry->getProductionObject()) && (search.underWay == nullptr || percent > search.percent))
		{
			search.underWay = entry->getProductionObject();
			search.percent = percent;
		}
	}
}

/// "A, B, C" without the shown thing. Things with the same name are named once.
UnicodeString joinOthers(const ThingList &things, const ThingTemplate *shown)
{
	std::vector<UnicodeString> names(1, shown->getDisplayName());
	for (size_t i = 0; i < things.size(); ++i)
	{
		const UnicodeString &name = things[i]->getDisplayName();
		if (!name.isEmpty() && std::find(names.begin(), names.end(), name) == names.end())
			names.push_back(name);
	}
	UnicodeString text;
	for (size_t i = 1; i < names.size(); ++i)
	{
		if (i > 1)
			text.concat(L", ");
		text.concat(names[i]);
	}
	return text;
}

/// TheSuperHackers @feature DarBaala 29/12/2026 Powers that are bought, but that nothing on the field carries, have no button.
/// The page then shows which unit or building they need, found in the rules of the game. Only looks, changes nothing in the match.
void findPowerCard(const Object *helper, Bool hasButtons)
{
	PowerCard &card = s_powerCard;
	card.state = PowerCard::NOTHING;
	card.others.clear();
	Player *player = helper->getControllingPlayer();
	const CommandSet *set = TheControlBar->findCommandSet(helper->getCommandSetString());
	if (set == nullptr || player == nullptr || player != ThePlayerList->getLocalPlayer() || player->isPlayerObserver())
		return;
	if (s_buildable.empty())
		findBuildable(player);

	ThingList common;		// carry every missing power
	ThingList together;	// carry all of them only together
	Bool isFirst = TRUE;
	Bool isNamed = TRUE;
	Int carried = 0;
	for (Int i = 0; i < MAX_COMMANDS; ++i)
	{
		const CommandButton *command = s_commands[i] != nullptr ? set->getCommandButton(i) : nullptr;
		if (command == nullptr || BitIsSet(command->getOptions(), SCRIPT_ONLY)
			|| (command->getCommandType() != GUI_COMMAND_SPECIAL_POWER_FROM_SHORTCUT && command->getCommandType() != GUI_COMMAND_SPECIAL_POWER_CONSTRUCT_FROM_SHORTCUT))
			continue;
		const SpecialPowerTemplate *power = command->getSpecialPowerTemplate();
		if (power == nullptr || (power->getRequiredScience() != SCIENCE_INVALID && !player->hasScience(power->getRequiredScience())))
			continue;
		if (player->findMostReadyShortcutSpecialPowerOfType(power->getSpecialPowerType()) != nullptr)
		{
			carried |= 1 << i;
			continue;
		}
		if (!isBought(player, power->getRequiredScience()))
			continue;

		const ThingList &all = getCarriers(power->getSpecialPowerType());
		ThingList carriers;
		for (size_t k = 0; k < all.size(); ++k)
		{
			if (player->allowedToBuild(all[k]))
				carriers.push_back(all[k]);
		}
		if (carriers.empty())
		{
			isNamed = FALSE;
			continue;
		}
		Bool isCovered = FALSE;
		ThingList both;
		for (size_t k = 0; k < carriers.size(); ++k)
		{
			isCovered = isCovered || contains(together, carriers[k]);
			if (isFirst || contains(common, carriers[k]))
				both.push_back(carriers[k]);
		}
		common.swap(both);
		if (!isCovered)
			together.push_back(carriers[0]);
		isFirst = FALSE;
	}
	// a new carrier does not always make the control bar look at its buttons again
	if (s_carriedPowers != -1 && s_carriedPowers != carried)
		TheControlBar->markUIDirty();
	s_carriedPowers = carried;

	if (isFirst)
	{
		if (!isNamed && !hasButtons)
			card.state = PowerCard::WORDS;
		return;
	}

	card.needsAll = common.empty();
	const ThingList &wanted = card.needsAll ? together : common;
	FieldSearch search = { &wanted, nullptr, 0 };
	search.makers.resize(s_offers.size(), PowerCard::MAKER_GONE);
	player->iterateObjects(searchField, &search);

	// what is under way, otherwise what can be built at once, otherwise the first
	const Offer *best = nullptr;
	card.makerState = PowerCard::MAKER_GONE;
	for (size_t i = 0; i < s_offers.size(); ++i)
	{
		const ThingTemplate *thing = s_offers[i].button->getThingTemplate();
		if (search.underWay != nullptr ? !thing->isEquivalentTo(search.underWay) : !contains(wanted, thing))
			continue;
		if (best != nullptr && search.makers[i] <= card.makerState)
			continue;
		best = &s_offers[i];
		card.makerState = search.makers[i];
	}
	card.state = search.underWay != nullptr ? PowerCard::UNDER_WAY : PowerCard::NEEDED;
	card.thing = search.underWay != nullptr ? search.underWay : best != nullptr ? (const ThingTemplate *)best->button->getThingTemplate() : wanted[0];
	card.maker = best != nullptr ? best->maker : nullptr;
	card.percent = clamp(0, search.percent, 100);
	card.cost = card.thing->calcCostToBuild(player);
	card.seconds = (card.thing->calcTimeToBuild(player) + LOGICFRAMES_PER_SECOND - 1) / LOGICFRAMES_PER_SECOND;
	card.image = card.thing->getSelectedPortraitImage();
	if (card.image == nullptr)
		card.image = card.thing->getButtonImage();
	if (card.image == nullptr && best != nullptr)
		card.image = best->button->getButtonImage();
	if (search.underWay == nullptr || card.needsAll)
		card.others = joinOthers(wanted, card.thing);
}

/// A disguised thing of an enemy shows what it pretends to be.
const ThingTemplate *getShownThing(const Object *object)
{
	const Drawable *drawable = object->getDrawable();
	if (drawable != nullptr && drawable->getStealthLook() == STEALTHLOOK_DISGUISED_ENEMY)
		return drawable->getTemplate();
	return object->getTemplate();
}

Content getContent()
{
	if (isShown(s_windows[W_PLAYERS]))
		return PLAYERS;
	if (isShown(s_windows[W_PLAYER]))
		return PLAYER;
	if (isShown(s_windows[W_COMMANDS]))
		return COMMANDS;
	if (isShown(s_windows[W_BEACONS]))
		return BEACON;
	if (isShown(s_windows[W_BUILDING]))
		return BUILDING;
	if (isShown(s_windows[W_TIMER]))
		return TIMER;
	return NOTHING;
}

//-------------------------------------------------------------------------------------------------
// Drawing: the background with all words. It is the first window that is drawn, the buttons come over it.
//-------------------------------------------------------------------------------------------------
void drawCell(const Page &page, Real x, Real y, Real width, Real height, Color color)
{
	page.fill(x, down(page, y), width, height, color);
}

void drawVertical(const Page &page, Real x, Real y, Real height)
{
	page.fill(x, down(page, y), 1.0f, height, THIN);
}

void drawMoney(const Page &page, Real top, Player *player)
{
	const Real x = PANEL_X + PADDING;
	UnicodeString amount(L"$\x00A0");
	const Money *money = player->getMoney();
	amount.concat(makeAmount(money->countMoney()));
	fitText(page, amount, x, down(page, top + 2.0f), 178.0f, 42.0f, 33.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);

	UnicodeString income(L"+");
	income.concat(makeAmount(money->getCashPerMinute()));
	const Real y = down(page, top + 38.0f);
	const Real width = page.text(income, x + 20.0f, y, 160.0f, 20.0f, 15.0f, MenuStyle::REGULAR, GREEN_TEXT);
	page.text(MenuText::get(MenuText::PANEL_PER_MINUTE), x + 20.0f + width + 5.0f, y, 160.0f - width, 20.0f, 15.0f, MenuStyle::REGULAR, SOFT);
}

struct EnergyState
{
	Int used, made;
	Bool isShort() const { return used > made; }
};

EnergyState getEnergy(Player *player)
{
	EnergyState state = { 0, 0 };
	if (player != nullptr && player->getEnergy() != nullptr)
	{
		state.used = player->getEnergy()->getConsumption();
		state.made = player->getEnergy()->getProduction();
	}
	return state;
}

void drawEnergyShapes(const Page &page, Real top, const EnergyState &state)
{
	const Real x = PANEL_X + 222.0f;
	const Real y = down(page, top + 12.0f);
	if (state.isShort())
		page.fill(x, y, 38.0f, 38.0f, RED);

	const Real left = x + 48.0f;
	const Real right = getAxis() - 78.0f;
	const Int most = max(state.used, state.made);
	if (most <= 0)
	{
		page.fill(left, down(page, top + 38.0f), right - left, 12.0f, BAR_EMPTY);
		return;
	}
	// one piece for one unit of energy, for more when the pieces would get too thin
	const Int each = (most + 39) / 40;
	const Int pieces = (most + each - 1) / each;
	const Real gap = pieces > 24 ? 2.0f : 3.0f;
	const Real width = (right - left + gap) / (Real)pieces;
	for (Int i = 0; i < pieces; ++i)
	{
		const Int unit = i * each;
		const Color color = unit >= state.made ? MenuStyle::fade(RED, 0.3f) : unit < state.used ? MenuStyle::ACCENT : BAR_EMPTY;
		page.fill(left + (Real)i * width, down(page, top + 38.0f), width - gap, 12.0f, color);
		if (unit >= state.made)
			page.frame(left + (Real)i * width, down(page, top + 38.0f), width - gap, 12.0f, 1.0f, RED);
	}
}

void drawEnergyWords(const Page &page, Real top, const EnergyState &state)
{
	const Real x = PANEL_X + 222.0f;
	const Real y = down(page, top + 12.0f);
	BattleSigns::draw(page, BattleSigns::BOLT, x + 4.0f, y + 4.0f, 30.0f, state.isShort() ? (Color)0xFF180603 : MenuStyle::ACCENT);

	const Real left = x + 48.0f;
	const Real right = getAxis() - 78.0f;
	const Real used = page.text(makeText(state.used), left, down(page, top + 7.0f), 100.0f, 25.0f, 19.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
	UnicodeString made;
	made.format(MenuText::get(MenuText::PANEL_OF), state.made);
	const Real madeWidth = page.text(made, left + used + 5.0f, down(page, top + 7.0f), 100.0f, 25.0f, 19.0f, MenuStyle::REGULAR, SOFT);
	UnicodeString spare;
	spare.format(MenuText::get(state.isShort() ? MenuText::PANEL_SHORT : MenuText::PANEL_SPARE), abs(state.made - state.used));
	const Real free = left + used + madeWidth + 17.0f;
	page.text(spare, free, down(page, top + 9.0f), right - free, 22.0f, 17.0f, state.isShort() ? MenuStyle::SEMIBOLD : MenuStyle::REGULAR,
		state.isShort() ? RED : MenuStyle::TEXT_SOFT, MenuStyle::RIGHT);
}

struct RankState
{
	Int rank, ranks, percent;
};

RankState getRank(const Player *player)
{
	RankState state;
	state.rank = player->getRankLevel();
	state.ranks = getRankCount();
	const Int needed = player->getSkillPointsLevelUp() - player->getSkillPointsLevelDown();
	state.percent = 100;
	if (needed > 0 && state.rank < state.ranks)
		state.percent = clamp(0, (Int)((__int64)(player->getSkillPoints() - player->getSkillPointsLevelDown()) * 100 / needed), 100);
	return state;
}

void drawRank(const Page &page, Real top, const RankState &state)
{
	const Real x = getAxis() + 84.0f;
	for (Int i = 0; i < state.ranks; ++i)
		BattleSigns::draw(page, BattleSigns::STAR, x + (Real)i * 30.0f, down(page, top + 11.0f), 24.0f, i < state.rank ? MenuStyle::ACCENT : STAR_OFF);
	UnicodeString text;
	text.format(MenuText::get(MenuText::RANK_PANEL), state.rank, state.ranks, state.percent);
	page.text(text, x, down(page, top + 35.0f), getRight() - POINTS_WIDTH - x - 6.0f, 22.0f, 16.0f, MenuStyle::REGULAR, SOFT);
}

const Image *getEmblem(const Player *player)
{
	const PlayerTemplate *side = player != nullptr ? player->getPlayerTemplate() : nullptr;
	const char *name = nullptr;
	if (side != nullptr)
	{
		const AsciiString base = side->getBaseSide();
		if (base.compareNoCase("USA") == 0)
			name = "SALogo";
		else if (base.compareNoCase("China") == 0)
			name = "SNLogo";
		else if (base.compareNoCase("GLA") == 0)
			name = "SULogo";
	}
	const Image *image = name != nullptr ? TheMappedImageCollection->findImageByName(name) : nullptr;
	return image != nullptr ? image : s_windows[W_LEFT]->winGetEnabledImage(0);	// the picture of the scheme, for those who only watch
}

/// Name, count, health, what is being built.
void drawWords(const Page &page, const Selection &selection, Content content)
{
	const Real x = s_wordsX;
	const Real width = s_divider - PADDING - x;
	const Real top = down(page, CONTENT_TOP);
	const Real bottom = top + CONTENT_HEIGHT;
	Object *object = selection.object;
	const ThingTemplate *thing = getShownThing(object);
	const UnicodeString name = selection.mixed ? UnicodeString(MenuText::get(MenuText::PANEL_MIXED)) : thing->getDisplayName();

	const ProductionUpdateInterface *production = object->getProductionUpdateInterface();
	const ProductionEntry *entry = production != nullptr && isShown(s_windows[W_QUEUE]) ? production->firstProduction() : nullptr;
	if (entry != nullptr || content == BUILDING || content == TIMER)
	{
		const Real barWidth = min(width, 240.0f);
		// between the name and the percentage: what is made, and above it a word about it as long as there is room
		const Real free = bottom - 41.0f - (top - 5.0f);
		const Real wordHeight = content == TIMER && entry == nullptr ? 0.0f : 21.0f;
		const Real nameHeight = drawFullName(page, name, x, top - 5.0f, width, entry != nullptr ? 46.0f : free - wordHeight);
		const Real wordY = top + max(26.0f, nameHeight - 5.0f);
		Real percent = 0.0f;
		UnicodeString shown;
		if (entry != nullptr)
		{
			const Bool isUnit = entry->getProductionType() == PRODUCTION_UNIT;
			percent = entry->getPercentComplete();
			UnicodeString what;
			if (isUnit && entry->getProductionObject() != nullptr)
				what = entry->getProductionObject()->getDisplayName();
			else if (!isUnit && entry->getProductionUpgrade() != nullptr)
				what = TheGameText->fetch(entry->getProductionUpgrade()->getDisplayNameLabel());
			Real whatY = wordY + 20.0f;
			MenuStyle::FittedName fitted = page.fitName(what, width, 23.0f, bottom - 41.0f - whatY, 17.0f, 14.0f, 14.0f, MenuStyle::REGULAR);
			if (fitted.isWhole && whatY + fitted.height <= bottom - 39.0f)
				page.text(MenuText::get(isUnit ? MenuText::PANEL_MAKING : MenuText::PANEL_RESEARCH), x, wordY, width, 21.0f, 16.0f, MenuStyle::REGULAR, SOFT);
			else
			{
				whatY = wordY;
				fitted = page.fitName(what, width, 23.0f, bottom - 41.0f - whatY, 17.0f, 14.0f, 14.0f, MenuStyle::REGULAR);
			}
			page.drawName(fitted, x, whatY, width, MenuStyle::REGULAR, SIGN_COLOR);
		}
		else if (content == BUILDING)
		{
			percent = object->getConstructionPercent();
			page.text(MenuText::get(MenuText::PANEL_BUILDING), x, wordY, width, 21.0f, 16.0f, MenuStyle::REGULAR, SOFT);
		}
		else
		{
			percent = (Real)(Int)(size_t)s_windows[W_TIMER_BAR]->winGetUserData();
			shown = GadgetStaticTextGetText(s_windows[W_TIMER_TEXT]);
		}
		percent = clamp(0.0f, percent, 100.0f);
		if (content == TIMER)
			fitText(page, shown, x, bottom - 40.0f, width, 28.0f, 20.0f, MenuStyle::REGULAR, SIGN_COLOR);
		else
		{
			shown.format(L"%d\x00A0%%", (Int)percent);
			page.text(shown, x, bottom - 41.0f, width, 29.0f, 22.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
		}
		page.fill(x, bottom - 6.0f, barWidth, 6.0f, BAR_EMPTY);
		if (percent > 0.0f)
			page.fill(x, bottom - 6.0f, barWidth * percent / 100.0f, 6.0f, MenuStyle::ACCENT);
		return;
	}

	const Real ownWidth = width - 240.0f < 190.0f ? min(width, 240.0f) : 220.0f;
	// what it can do stands on the right when there is room for it
	const UnicodeString &text = getDescription(thing);
	const Real textX = x + ownWidth + 36.0f;
	const Real textWidth = x + width - textX;
	Real size = 0.0f;
	if (!selection.mixed && width - ownWidth > 150.0f && content != BEACON && !text.isEmpty())
	{
		size = page.paragraphHeight(text, textWidth, 16.0f, MenuStyle::REGULAR) <= CONTENT_HEIGHT + 10.0f ? 16.0f : 14.0f;
		if (page.paragraphHeight(text, textWidth, size, MenuStyle::REGULAR) > CONTENT_HEIGHT + 10.0f)
			size = 0.0f;
	}
	Real countWidth = 0.0f;
	if (selection.count > 1)
	{
		UnicodeString count;
		count.format(L"\x00D7\x00A0%d", selection.count);
		countWidth = page.textWidth(count, 19.0f, MenuStyle::REGULAR) + 2.0f;
		page.text(count, x + ownWidth - countWidth, top - 4.0f, countWidth, 25.0f, 19.0f, MenuStyle::REGULAR, (Color)0xFFC3CFDA, MenuStyle::RIGHT);
		countWidth += 8.0f;
	}
	const Real nameWidth = selection.count > 1 || size > 0.0f ? ownWidth - countWidth : width;
	drawFullName(page, name, x, top - 5.0f, nameWidth, bottom - 43.0f - (top - 5.0f));
	if (selection.maxHealth > 0.0f && content != BEACON)
	{
		const Real part = clamp(0.0f, selection.health / selection.maxHealth, 1.0f);
		UnicodeString percent;
		percent.format(L"%d\x00A0%%", max(part > 0.0f ? 1 : 0, (Int)(part * 100.0f + 0.5f)));
		const Real percentWidth = page.text(percent, x, bottom - 41.0f, ownWidth, 29.0f, 22.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
		page.text(MenuText::get(MenuText::PANEL_HEALTH), x + percentWidth + 10.0f, bottom - 37.0f, ownWidth - percentWidth - 10.0f, 23.0f, 16.0f, MenuStyle::REGULAR, SOFT);
		page.fill(x, bottom - 6.0f, ownWidth, 6.0f, BAR_EMPTY);
		if (part > 0.0f)
			page.fill(x, bottom - 6.0f, ownWidth * part, 6.0f, part > 0.5f ? GREEN : part > 0.25f ? MenuStyle::ACCENT : RED);
	}
	if (size > 0.0f)
	{
		page.fill(x + ownWidth + 18.0f, top, 1.0f, CONTENT_HEIGHT, THIN);
		page.paragraph(text, textX, top - 4.0f, textWidth, size, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	}
}

struct CardLine
{
	UnicodeString text;
	Real size;
	MenuStyle::Weight weight;
	Color color;
};

void addLine(std::vector<CardLine> &lines, const UnicodeString &text, Real size, MenuStyle::Weight weight, Color color)
{
	const CardLine line = { text, size, weight, color };
	lines.push_back(line);
}

UnicodeString insertName(MenuText::Id id, const UnicodeString &name)
{
	UnicodeString text;
	text.format(MenuText::get(id), name.str());
	return text;
}

/// Picture, name, maker, price and time. Smaller beside buttons.
void drawPowerCard(const Page &page)
{
	const PowerCard &card = s_powerCard;
	const Bool isSmall = s_arrangement.commands != 0;
	const Real top = down(page, CONTENT_TOP);
	Real x = s_powerCardX;
	if (isSmall)
		drawVertical(page, x - PADDING, CONTENT_TOP, CONTENT_HEIGHT);

	if (card.image != nullptr)
	{
		const Real width = isSmall ? CARD_PICTURE_WIDTH : PORTRAIT_WIDTH;
		const Real height = isSmall ? CARD_PICTURE_HEIGHT : CONTENT_HEIGHT;
		Box box;
		box.x = page.pixelX(x);
		box.y = page.pixelY(top);
		box.width = page.pixelX(x + width) - box.x;
		box.height = page.pixelY(top + height) - box.y;
		drawPicture(card.image, box, MenuStyle::WHITE, FALSE);
		drawFrame(box, page.pixels(1.0f), EDGE);
		x += width + (isSmall ? 14.0f : 24.0f);
	}

	const Real big = isSmall ? 20.0f : 27.0f;
	const Real middle = isSmall ? 17.0f : 21.0f;
	const Real little = isSmall ? 16.0f : 18.0f;
	std::vector<CardLine> lines;
	if (isSmall && card.state == PowerCard::NEEDED)
		addLine(lines, MenuText::get(MenuText::PANEL_CARD_REST), little, MenuStyle::REGULAR, SOFT);
	addLine(lines, insertName(card.state == PowerCard::UNDER_WAY ? MenuText::PANEL_CARD_UNDER_WAY : MenuText::PANEL_CARD_NEED, card.thing->getDisplayName()),
		big, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
	if (card.state == PowerCard::UNDER_WAY)
	{
		UnicodeString done;
		done.format(MenuText::get(MenuText::PANEL_CARD_DONE), card.percent);
		addLine(lines, done, middle, MenuStyle::REGULAR, SIGN_COLOR);
		addLine(lines, MenuText::get(MenuText::PANEL_CARD_SOON), little, MenuStyle::REGULAR, SOFT);
	}
	else
	{
		UnicodeString price;
		price.format(MenuText::get(getForm(card.seconds, MenuText::PANEL_CARD_PRICE_ONE, MenuText::PANEL_CARD_PRICE_FEW, MenuText::PANEL_CARD_PRICE_MANY)),
			makeAmount(card.cost).str(), card.seconds);
		const Bool isMakerMissing = card.maker != nullptr && card.maker->isKindOf(KINDOF_STRUCTURE) && card.makerState == PowerCard::MAKER_GONE;
		if (isMakerMissing)	// the price belongs to the name above it, not to the building that comes first
			addLine(lines, price, little, MenuStyle::REGULAR, SOFT);
		if (card.maker != nullptr)
		{
			UnicodeString maker = card.maker->getDisplayName();
			if (card.makerState == PowerCard::MAKER_SOON)
				maker = insertName(MenuText::PANEL_CARD_MAKER_SOON, maker);
			else if (card.makerState == PowerCard::MAKER_GONE && !isMakerMissing)
				maker = insertName(MenuText::PANEL_CARD_MAKER_GONE, maker);
			addLine(lines, insertName(isMakerMissing ? MenuText::PANEL_CARD_FIRST : card.maker->isKindOf(KINDOF_STRUCTURE) ? MenuText::PANEL_CARD_WHERE : MenuText::PANEL_CARD_WHO, maker),
				middle, MenuStyle::REGULAR, isMakerMissing ? MenuStyle::ACCENT : SIGN_COLOR);
		}
		if (!isMakerMissing)
			addLine(lines, price, little, MenuStyle::REGULAR, SOFT);
	}
	if (!card.others.isEmpty())
		addLine(lines, insertName(card.needsAll ? MenuText::PANEL_CARD_ALSO : MenuText::PANEL_CARD_OR, card.others), little, MenuStyle::REGULAR, SOFT);

	// long names take more lines, then everything gets smaller until it fits
	const Real width = getRight() - PADDING - x;
	const Real gap = isSmall ? 0.0f : 4.0f;
	Real part = 1.0f;
	Real height = 0.0f;
	for (; ; part -= 0.05f)
	{
		height = gap * (Real)(lines.size() - 1);
		for (size_t i = 0; i < lines.size(); ++i)
			height += page.paragraphHeight(lines[i].text, width, lines[i].size * part, lines[i].weight);
		if (height <= CONTENT_HEIGHT + 10.0f || part < 0.7f)
			break;
	}
	Real y = top - 5.0f;
	for (size_t i = 0; i < lines.size(); ++i)
		y += page.paragraph(lines[i].text, x, y, width, lines[i].size * part, lines[i].weight, lines[i].color) + gap;
}

/// The powers of a general have a title and names instead of a picture, a name and health.
void drawHelper(const Page &page, const Selection &selection)
{
	drawVertical(page, s_divider, BLOCK_TOP, BOTTOM - BLOCK_TOP);
	const Real x = PANEL_X + PADDING;
	const Real top = down(page, CONTENT_TOP);
	const Real textX = s_divider + PADDING;
	const Real textWidth = getRight() - PADDING - textX;
	if (s_arrangement.helper == SWITCH)
	{
		const SwitchWords &words = getSwitchWords(selection.object->getTemplate());
		drawFullName(page, words.name, x, top - 5.0f, s_divider - PADDING - x, CONTENT_HEIGHT);
		page.paragraph(words.text, textX, top - 4.0f, textWidth, 16.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		return;
	}
	page.text(MenuText::get(MenuText::PANEL_POWERS), x, top - 5.0f, s_divider - PADDING - x, 26.0f, 20.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
	if (s_powerCard.state == PowerCard::WORDS)
		page.paragraph(MenuText::get(MenuText::PANEL_POWERS_NO_CARRIER), textX, top - 4.0f, textWidth, 17.0f, MenuStyle::REGULAR, SIGN_COLOR);
	else if (s_arrangement.powerCard)
		drawPowerCard(page);
	else if (s_arrangement.commands == 0)
		page.paragraph(MenuText::get(MenuText::PANEL_NO_POWERS), textX, top - 4.0f, textWidth, 17.0f, MenuStyle::REGULAR, SOFT);
	if (s_powerNameWidth <= 0.0f)
		return;
	for (Int i = 0; i < s_slots; ++i)
	{
		const CommandButton *command = isShown(s_commands[i]) ? (const CommandButton *)GadgetButtonGetData(s_commands[i]) : nullptr;
		if (command == nullptr)
			continue;
		const UnicodeString &name = getKey(command).name;
		const Box box = getBox(s_commands[i]);
		const MenuStyle::FittedName fitted = page.fitName(name, s_powerNameWidth, 23.0f, COMMAND_HEIGHT, 16.0f, 16.0f, 13.0f, MenuStyle::REGULAR);
		page.drawName(fitted, toUnits(page, box.x + box.width) + POWER_NAME_GAP, toUnits(page, box.y) + (COMMAND_HEIGHT - fitted.height) * 0.5f, s_powerNameWidth,
			MenuStyle::REGULAR, BitIsSet(s_commands[i]->winGetStatus(), WIN_STATUS_ENABLED) ? SIGN_COLOR : SOFT);
	}
}

void drawBlock(const Page &page, Content content)
{
	if (content == PLAYERS || content == PLAYER)
	{
		if (s_arrangement.watchedUnit)
			drawVertical(page, s_divider, BLOCK_TOP, BOTTOM - BLOCK_TOP);
		return;
	}
	const Real x = PANEL_X + PADDING;
	const Selection selection = getSelection();
	const Real commandWidth = getCommandWidth();
	if (selection.object == nullptr)
	{
		// the places stay faintly visible
		drawVertical(page, s_divider, BLOCK_TOP, BOTTOM - BLOCK_TOP);
		drawCell(page, x, CONTENT_TOP, PORTRAIT_WIDTH, CONTENT_HEIGHT, PLACE);
		for (Int i = 0; i < 9; ++i)
			drawCell(page, x + PORTRAIT_WIDTH + 12.0f + (Real)(i % 3) * (CELL_WIDTH + CELL_GAP), CONTENT_TOP + (Real)(i / 3) * (CELL_HEIGHT + CELL_GAP),
				CELL_WIDTH, CELL_HEIGHT, PLACE);
		for (Int i = 0; i < s_slots; ++i)
			drawCell(page, s_divider + PADDING + (Real)(i / 2) * (commandWidth + COMMAND_GAP), CONTENT_TOP + (Real)(i % 2) * (COMMAND_HEIGHT + COMMAND_GAP),
				commandWidth, COMMAND_HEIGHT, PLACE);
		page.paragraph(MenuText::get(MenuText::PANEL_NOTHING), s_wordsX, down(page, CONTENT_TOP - 5.0f), s_divider - PADDING - s_wordsX, 20.0f, MenuStyle::REGULAR, SOFT);
		return;
	}

	if (s_arrangement.helper != NO_HELPER && getHelper(selection) != NO_HELPER)
	{
		drawHelper(page, selection);
		return;
	}

	drawVertical(page, s_divider, BLOCK_TOP, BOTTOM - BLOCK_TOP);
	for (size_t i = 0; i < s_columnLines.size(); ++i)
		drawVertical(page, s_columnLines[i], CONTENT_TOP, CONTENT_HEIGHT);

	// The window of the picture hides while there is a queue, here both are seen.
	GameWindow *portrait = s_windows[W_PORTRAIT];
	const Image *image = portrait->winGetEnabledImage(0);
	const Bool isHiddenOne = selection.object->isKindOf(KINDOF_SHOW_PORTRAIT_WHEN_CONTROLLED) && !selection.object->isLocallyControlled();
	if (selection.mixed || image == nullptr || isHiddenOne)
		drawCell(page, x, CONTENT_TOP, PORTRAIT_WIDTH, CONTENT_HEIGHT, SLOT);
	else if (isShown(s_windows[W_QUEUE]))
		drawPicture(image, getBox(portrait), MenuStyle::WHITE, FALSE);
	drawWords(page, selection, content);
}

const WindowId s_smallButtons[6] = { W_ATTACK, W_OPTIONS, W_WORKER, W_BEACON, W_CHAT, W_FOLD };

BattleSigns::Sign getSmallSign(WindowId id)
{
	switch (id)
	{
		case W_ATTACK: return BattleSigns::WARNING;
		case W_OPTIONS: return BattleSigns::MENU;
		case W_WORKER: return BattleSigns::WORKER;
		case W_BEACON: return BattleSigns::FLAG;
		case W_CHAT: return BattleSigns::CHAT;
		default: return isLow() ? BattleSigns::UNFOLD : BattleSigns::FOLD;
	}
}

void drawSmallSign(const Page &page, WindowId id, Color color)
{
	const Box box = getBox(s_windows[id]);
	BattleSigns::draw(page, getSmallSign(id), toUnits(page, box.x) + (toUnits(page, box.width) - 25.0f) * 0.5f,
		toUnits(page, box.y) + (toUnits(page, box.height) - 25.0f) * 0.5f, 25.0f, color);
}

void drawBack(GameWindow *, WinInstanceData *)
{
	const Page page = getPage();
	const Bool low = isLow();
	const Real top = low ? BAR_TOP_LOW : BAR_TOP;
	const Real right = getRight();
	const Real axis = getAxis();
	Player *player = TheControlBar->getCurrentlyViewedPlayer();
	const EnergyState energy = getEnergy(player);
	const Color leftLine = energy.isShort() ? RED : MenuStyle::ACCENT;

	TheDisplay->beginBatch();
	if (low)
	{
		drawCell(page, MARGIN, top, right - MARGIN, BAR_HEIGHT, PLATE);
		drawCell(page, MARGIN, top, axis - MARGIN, 3.0f, leftLine);
	}
	else
	{
		drawCell(page, MARGIN, MAP_TOP, PANEL_X - MARGIN, BOTTOM - MAP_TOP, PLATE);
		drawCell(page, PANEL_X, top, right - PANEL_X, BOTTOM - top, PLATE);
		drawCell(page, PANEL_X, top, getHalf(), 3.0f, leftLine);
		drawCell(page, PANEL_X, BLOCK_TOP, right - PANEL_X, 1.0f, THIN);
		// the edge around both parts
		drawCell(page, MARGIN - 1.0f, MAP_TOP - 1.0f, PANEL_X - MARGIN + 1.0f, 1.0f, EDGE);
		drawCell(page, MARGIN - 1.0f, MAP_TOP, 1.0f, BOTTOM - MAP_TOP, EDGE);
		drawCell(page, MARGIN - 1.0f, BOTTOM, right - MARGIN + 2.0f, 1.0f, EDGE);
		drawCell(page, right, top, 1.0f, BOTTOM - top, EDGE);
		drawVertical(page, COLUMN_X - 1.0f, MAP_TOP, MAP_SIZE);
	}
	drawCell(page, axis, top, right - axis, 3.0f, MenuStyle::ACCENT);
	drawVertical(page, PANEL_X, top + (low ? 3.0f : 0.0f), low ? BAR_HEIGHT - 3.0f : BOTTOM - top);
	if (player != nullptr)
	{
		drawVertical(page, PANEL_X + 204.0f, top + 14.0f, BAR_HEIGHT - 26.0f);
		drawEnergyShapes(page, top, energy);
	}
	TheDisplay->endBatch();

	for (Int i = 0; i < ARRAY_SIZE(s_smallButtons); ++i)
	{
		if (s_windows[s_smallButtons[i]]->winIsHidden())
			drawSmallSign(page, s_smallButtons[i], SIGN_OFF);
	}
	if (player != nullptr)
	{
		BattleSigns::draw(page, BattleSigns::UP, PANEL_X + PADDING + 2.0f, down(page, top + 43.0f), 12.0f, GREEN);
		drawMoney(page, top, player);
		drawEnergyWords(page, top, energy);
		drawRank(page, top, getRank(player));
	}
	if (!low)
		drawBlock(page, getContent());
}

/// The circle in the middle of the bar, over everything.
void drawFront(GameWindow *, WinInstanceData *)
{
	const Page page = getPage();
	const Real x = getAxis();
	const Real y = down(page, (isLow() ? BAR_TOP_LOW : BAR_TOP) + 2.0f);
	Player *player = TheControlBar->getCurrentlyViewedPlayer();
	drawEmblem(page, x, y, EMBLEM_SIZE, player);
}

//-------------------------------------------------------------------------------------------------
// Drawing: the buttons
//-------------------------------------------------------------------------------------------------
void drawNothing(GameWindow *, WinInstanceData *)
{
}

void drawSmallButton(GameWindow *window, WinInstanceData *instData)
{
	WindowId id = W_ATTACK;
	for (Int i = 0; i < ARRAY_SIZE(s_smallButtons); ++i)
	{
		if (s_windows[s_smallButtons[i]] == window)
			id = s_smallButtons[i];
	}
	const Page page = getPage();
	const Box box = getBox(window);
	const Bool enabled = BitIsSet(window->winGetStatus(), WIN_STATUS_ENABLED);
	Color color = enabled ? SIGN_COLOR : SIGN_OFF;
	if (id == W_ATTACK)
	{
		// the game disables this window for each flash
		if (!enabled)
			TheDisplay->drawFillRect(box.x, box.y, box.width, box.height, MenuStyle::ACCENT);
		color = enabled ? SIGN_OFF : MenuStyle::ACCENT_TEXT;
	}
	else if (enabled && BitIsSet(instData->getState(), WIN_STATE_HILITED))
	{
		TheDisplay->drawFillRect(box.x, box.y, box.width, box.height, BitIsSet(instData->getState(), WIN_STATE_SELECTED) ? MenuStyle::FIELD_HOVER : MenuStyle::FIELD);
		color = MenuStyle::WHITE;
	}
	drawSmallSign(page, id, color);
	if (id == W_WORKER)
	{
		const Int count = TheInGameUI->getIdleWorkerCount();
		if (count > 0)
			page.text(makeText(count), toUnits(page, box.x), toUnits(page, box.y + box.height) - 19.0f, toUnits(page, box.width) - 4.0f, 18.0f, 15.0f,
				MenuStyle::SEMIBOLD, MenuStyle::WHITE, MenuStyle::RIGHT);
	}
}

void drawPoints(GameWindow *window, WinInstanceData *instData)
{
	const Page page = getPage();
	const Box box = getBox(window);
	const Bool enabled = BitIsSet(window->winGetStatus(), WIN_STATUS_ENABLED);
	const Player *player = ThePlayerList->getLocalPlayer();
	if (!enabled && TheControlBar->getCurrentlyViewedPlayer() == nullptr)
		return;	// somebody who only watches has no points
	const Int points = !enabled ? -1 : player != nullptr && player->isPlayerActive() ? player->getSciencePurchasePoints() : 0;
	drawPointsField(page, toUnits(page, box.x), toUnits(page, box.y), toUnits(page, box.width), toUnits(page, box.height), points,
		enabled && BitIsSet(instData->getState(), WIN_STATE_HILITED));
}

/// The tile with a letter or a number in the left upper corner.
void drawTile(const Page &page, const UnicodeString &text, const Box &box)
{
	const Real width = max(20.0f, page.textWidth(text, 15.0f, MenuStyle::SEMIBOLD) + 8.0f);
	const Real x = toUnits(page, box.x);
	const Real y = toUnits(page, box.y);
	page.fill(x, y, width, 20.0f, (Color)0xDB060C14);
	page.text(text, x, y, width, 19.0f, 15.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE, MenuStyle::CENTER);
}

/// Hover, pressed, switched on, blinking.
void drawButtonState(const Page &page, GameWindow *window, WinInstanceData *instData, const Box &box)
{
	const UnsignedInt status = window->winGetStatus();
	const UnsignedInt state = instData->getState();
	const Bool enabled = BitIsSet(status, WIN_STATUS_ENABLED);
	if (BitIsSet(status, WIN_STATUS_FLASHING))
	{
		TheDisplay->drawFillRect(box.x, box.y, box.width, box.height, MenuStyle::fade(MenuStyle::ACCENT, 0.35f));
		drawFrame(box, page.pixels(3.0f), MenuStyle::ACCENT);
	}
	if (!enabled)
		return;
	const Bool pressed = BitIsSet(state, WIN_STATE_SELECTED);
	if (pressed)
	{
		TheDisplay->drawFillRect(box.x, box.y, box.width, box.height, MenuStyle::fade(MenuStyle::ACCENT, 0.18f));
		drawFrame(box, page.pixels(2.5f), MenuStyle::ACCENT);
	}
	else if (BitIsSet(state, WIN_STATE_HILITED))
	{
		TheDisplay->drawFillRect(box.x, box.y, box.width, box.height, (Color)0x1EFFFFFF);
		drawFrame(box, page.pixels(2.0f), MenuStyle::WHITE);
	}
}

void drawClock(GameWindow *window, const Box &box)
{
	PushButtonData *data = (PushButtonData *)window->winGetUserData();
	if (data == nullptr || !data->drawClock)
		return;
	const Color color = (Color)0xBD060C14;
	if (data->drawClock == NORMAL_CLOCK)
		TheDisplay->drawRectClock(box.x, box.y, box.width, box.height, data->percentClock, color);
	else if (data->drawClock == INVERSE_CLOCK)
		TheDisplay->drawRemainingRectClock(box.x, box.y, box.width, box.height, data->percentClock, color);
	data->drawClock = NO_CLOCK;
}

void drawButtonPicture(GameWindow *window, const Box &box)
{
	const UnsignedInt status = window->winGetStatus();
	Color color = MenuStyle::WHITE;
	Bool gray = FALSE;
	if (!BitIsSet(status, WIN_STATUS_ENABLED) && !BitIsSet(status, WIN_STATUS_NOT_READY))
	{
		gray = !BitIsSet(status, WIN_STATUS_ALWAYS_COLOR);
		color = gray ? MenuStyle::WHITE : (Color)0xFF909090;
	}
	drawPicture(window->winGetEnabledImage(0), box, color, gray);
	const PushButtonData *data = (const PushButtonData *)window->winGetUserData();
	if (data != nullptr && data->overlayImage != nullptr)
		TheDisplay->drawImage(data->overlayImage, box.x, box.y, box.x + box.width, box.y + box.height);
}

void drawCommand(GameWindow *window, WinInstanceData *instData)
{
	const Page page = getPage();
	const Box box = getBox(window);
	drawButtonPicture(window, box);
	drawClock(window, box);
	const CommandButton *command = (const CommandButton *)GadgetButtonGetData(window);
	if (command != nullptr)
	{
		const GUICommandType type = command->getCommandType();
		if (type == GUI_COMMAND_PLAYER_UPGRADE || type == GUI_COMMAND_OBJECT_UPGRADE)
			BattleSigns::draw(page, BattleSigns::CORNER, toUnits(page, box.x + box.width) - 14.0f, toUnits(page, box.y + box.height) - 14.0f, 14.0f, MenuStyle::ACCENT);
		drawButtonState(page, window, instData, box);
		const UnicodeString &key = getKey(command).letter;
		if (!key.isEmpty())
			drawTile(page, key, box);
	}
	if (instData->getTextLength() > 0)
		page.text(instData->getText(), toUnits(page, box.x), toUnits(page, box.y), toUnits(page, box.width), toUnits(page, box.height), 18.0f,
			MenuStyle::SEMIBOLD, MenuStyle::WHITE, MenuStyle::CENTER);
}

void drawQueue(GameWindow *window, WinInstanceData *instData)
{
	const Page page = getPage();
	const Box box = getBox(window);
	if (!BitIsSet(window->winGetStatus(), WIN_STATUS_ENABLED))
	{
		TheDisplay->drawFillRect(box.x, box.y, box.width, box.height, SLOT);
		return;
	}
	drawButtonPicture(window, box);
	const PushButtonData *data = (const PushButtonData *)window->winGetUserData();
	const Int percent = data != nullptr && data->drawClock ? data->percentClock : -1;
	drawClock(window, box);
	drawButtonState(page, window, instData, box);
	if (percent >= 0)
		TheDisplay->drawFillRect(box.x, box.y + box.height - page.pixels(4.0f), box.width * min(percent, 100) / 100, page.pixels(4.0f), MenuStyle::ACCENT);
}

/// The picture of the selected thing and its improvements.
void drawUnitPicture(GameWindow *window, WinInstanceData *)
{
	if (getSelection().mixed)
		return;
	drawButtonPicture(window, getBox(window));
}

/// Films of the campaign stand in the place of the picture.
void drawLeft(GameWindow *, WinInstanceData *instData)
{
	if (instData->m_videoBuffer == nullptr)
		return;
	const Page page = getPage();
	const Int x = page.pixelX(PANEL_X + PADDING);
	const Int y = page.pixelY(down(page, CONTENT_TOP));
	TheDisplay->drawVideoBuffer(instData->m_videoBuffer, x, y, x + page.pixels(PORTRAIT_WIDTH), y + page.pixels(CONTENT_HEIGHT));
}

//-------------------------------------------------------------------------------------------------
// Drawing: players for those who watch
//-------------------------------------------------------------------------------------------------
void drawPlayerButton(GameWindow *window, WinInstanceData *instData)
{
	const Page page = getPage();
	const Box box = getBox(window);
	const Real x = toUnits(page, box.x);
	const Real y = toUnits(page, box.y);
	const Real width = toUnits(page, box.width);
	const Real height = toUnits(page, box.height);
	const Bool hilited = BitIsSet(instData->getState(), WIN_STATE_HILITED);
	page.fill(x, y, width, height, hilited ? MenuStyle::FIELD : PLACE);
	const Player *player = (const Player *)GadgetButtonGetData(window);
	if (player != nullptr)
		page.fill(x, y, 5.0f, height, player->getPlayerColor());
	page.image(window->winGetEnabledImage(0), x + 15.0f, y + (height - 38.0f) * 0.5f, 46.0f, 38.0f, TRUE);
	for (Int i = 0; i < MAX_PLAYER_BUTTONS; ++i)
	{
		if (s_players[i] != window || !isShown(s_playerTexts[i]))
			continue;
		const UnicodeString text = GadgetStaticTextGetText(s_playerTexts[i]);
		const Color color = hilited ? MenuStyle::WHITE : MenuStyle::TEXT;
		const Real lines = page.paragraphHeight(text, width - 80.0f, 16.0f, MenuStyle::REGULAR);
		if (page.textWidth(text, 18.0f, MenuStyle::REGULAR) > width - 80.0f && lines <= height)
			page.paragraph(text, x + 72.0f, y + (height - lines) * 0.5f, width - 80.0f, 16.0f, MenuStyle::REGULAR, color);
		else
			fitText(page, text, x + 72.0f, y, width - 80.0f, height, 18.0f, MenuStyle::REGULAR, color);
	}
}

void drawFlag(GameWindow *window, WinInstanceData *)
{
	const Page page = getPage();
	const Box box = getBox(window);
	page.image(window->winGetEnabledImage(0), toUnits(page, box.x), toUnits(page, box.y), toUnits(page, box.width), toUnits(page, box.height), TRUE);
}

void drawStaticText(GameWindow *window, Real size, MenuStyle::Weight weight, Color color)
{
	const Page page = getPage();
	const Box box = getBox(window);
	const UnicodeString text = GadgetStaticTextGetText(window);
	UnicodeString line;		// some labels of the game are broken for a narrow place
	for (Int i = 0; i < text.getLength(); ++i)
	{
		if (text.getCharAt(i) != L'\n')
			line.concat(text.getCharAt(i));
		else if (line.getLength() > 0 && line.getCharAt(line.getLength() - 1) != L' ')
			line.concat(L' ');
	}
	fitText(page, line, toUnits(page, box.x), toUnits(page, box.y), toUnits(page, box.width), toUnits(page, box.height), size, weight, color);
}

void drawLabel(GameWindow *window, WinInstanceData *)
{
	drawStaticText(window, 16.0f, MenuStyle::REGULAR, SOFT);
}

void drawCount(GameWindow *window, WinInstanceData *)
{
	drawStaticText(window, 30.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
}

void drawName(GameWindow *window, WinInstanceData *)
{
	const Page page = getPage();
	const Box box = getBox(window);
	const Player *player = TheControlBar->getObserverLookAtPlayer();
	if (player != nullptr)
		page.fill(toUnits(page, box.x), toUnits(page, box.y) + 5.0f, 5.0f, toUnits(page, box.height) - 10.0f, player->getPlayerColor());
	fitText(page, GadgetStaticTextGetText(window), toUnits(page, box.x) + 15.0f, toUnits(page, box.y), toUnits(page, box.width) - 15.0f, toUnits(page, box.height),
		22.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
}

//-------------------------------------------------------------------------------------------------
// Drawing: the powers at the right edge
//-------------------------------------------------------------------------------------------------
struct Countdown
{
	const CommandButton *command;
	Int seconds;		///< negative: unknown
};
Countdown s_countdowns[MAX_SPECIAL_POWER_SHORTCUTS];
UnsignedInt s_countdownFrame = 0;

void updateCountdowns()
{
	const UnsignedInt frame = TheGameLogic->getFrame();
	if (frame - s_countdownFrame < LOGICFRAMES_PER_SECOND / 6 && frame >= s_countdownFrame)
		return;
	s_countdownFrame = frame;
	Player *player = ThePlayerList->getLocalPlayer();
	for (Int i = 0; i < MAX_SPECIAL_POWER_SHORTCUTS; ++i)
	{
		Countdown &countdown = s_countdowns[i];
		countdown.command = nullptr;
		countdown.seconds = -1;
		GameWindow *button = TheControlBar->getSpecialPowerShortcutButton(i);
		if (!isShown(button) || !BitIsSet(button->winGetStatus(), WIN_STATUS_NOT_READY))
			continue;
		const CommandButton *command = (const CommandButton *)GadgetButtonGetData(button);
		const SpecialPowerTemplate *power = command != nullptr ? command->getSpecialPowerTemplate() : nullptr;
		if (power == nullptr)
			continue;
		Object *object = player->findMostReadyShortcutSpecialPowerOfType(power->getSpecialPowerType());
		const SpecialPowerModuleInterface *module = object != nullptr ? object->getSpecialPowerModule(power) : nullptr;
		if (module == nullptr)
			continue;
		const UnsignedInt ready = module->getReadyFrame();
		countdown.command = command;
		countdown.seconds = ready > frame ? (Int)((ready - frame + LOGICFRAMES_PER_SECOND - 1) / LOGICFRAMES_PER_SECOND) : 0;
	}
}

void drawShortcut(GameWindow *window, WinInstanceData *instData)
{
	const Page page = getPage();
	const Box box = getBox(window);
	if (BattlePoints::isCovering(box.x + box.width / 2, box.y + box.height / 2))
		return;
	const CommandButton *command = (const CommandButton *)GadgetButtonGetData(window);
	Int seconds = -1;
	for (Int i = 0; i < MAX_SPECIAL_POWER_SHORTCUTS; ++i)
	{
		if (command != nullptr && s_countdowns[i].command == command && TheControlBar->getSpecialPowerShortcutButton(i) == window)
			seconds = s_countdowns[i].seconds;
	}
	const Bool waits = BitIsSet(window->winGetStatus(), WIN_STATUS_NOT_READY);
	if (waits)
	{
		drawPicture(window->winGetEnabledImage(0), box, (Color)0xFF6B6B6B, FALSE);
		PushButtonData *data = (PushButtonData *)window->winGetUserData();
		if (data != nullptr)
			data->drawClock = NO_CLOCK;
		UnicodeString time;
		if (seconds > 0)	// without a time it stands still, mostly because there is no energy
			time.format(L"%d:%2.2d", seconds / 60, seconds % 60);
		else if (getEnergy(ThePlayerList->getLocalPlayer()).isShort())
			BattleSigns::draw(page, BattleSigns::BOLT, toUnits(page, box.x) + 23.0f, toUnits(page, box.y) + 16.0f, 28.0f, RED);
		if (!time.isEmpty())
			page.text(time, toUnits(page, box.x), toUnits(page, box.y), toUnits(page, box.width), toUnits(page, box.height), 20.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE, MenuStyle::CENTER);
	}
	else
	{
		drawButtonPicture(window, box);
		drawClock(window, box);
	}
	const Box around = { box.x - 1, box.y - 1, box.width + 2, box.height + 2 };
	drawFrame(around, 1, (Color)0x38FFFFFF);
	if (BitIsSet(window->winGetStatus(), WIN_STATUS_ENABLED))
		TheDisplay->drawFillRect(box.x, box.y + box.height - page.pixels(4.0f), box.width, page.pixels(4.0f), MenuStyle::ACCENT);
	drawButtonState(page, window, instData, box);
	if (instData->getTextLength() > 0)	// how many of them are ready
		drawTile(page, instData->getText(), box);
}

//-------------------------------------------------------------------------------------------------
// Drawing: the description of a button
//-------------------------------------------------------------------------------------------------
GameWindow *s_descriptionName = nullptr;
GameWindow *s_descriptionCost = nullptr;
UnicodeString s_descriptionText;
UnicodeString s_requirement;	///< what is missing for it

Real getDescriptionCostWidth(const Page &page)
{
	return isShown(s_descriptionCost) ? page.textWidth(GadgetStaticTextGetText(s_descriptionCost), 18.0f, MenuStyle::SEMIBOLD) + 14.0f : 0.0f;
}

MenuStyle::FittedName getDescriptionTitle(const Page &page)
{
	return page.fitName(withoutKey(GadgetStaticTextGetText(s_descriptionName)), DESCRIPTION_WIDTH - 36.0f - getDescriptionCostWidth(page), 28.0f, 84.0f, 20.0f, 16.0f, 16.0f,
		MenuStyle::SEMIBOLD);
}

void drawDescription(GameWindow *window, WinInstanceData *)
{
	const Page page = getPage();
	const Box box = getBox(window);
	const Real x = toUnits(page, box.x);
	const Real y = toUnits(page, box.y);
	const Real width = toUnits(page, box.width);
	page.fill(x, y, width, toUnits(page, box.height), (Color)0xF0060C14);
	page.frame(x, y, width, toUnits(page, box.height), 1.0f, EDGE);
	const Real costWidth = getDescriptionCostWidth(page);
	if (costWidth > 0.0f)
		page.text(GadgetStaticTextGetText(s_descriptionCost), x + width - 6.0f - costWidth, y + 12.0f, costWidth - 12.0f, 28.0f, 18.0f, MenuStyle::SEMIBOLD, MenuStyle::ACCENT,
			MenuStyle::RIGHT);
	const MenuStyle::FittedName title = getDescriptionTitle(page);
	page.drawName(title, x + 18.0f, y + 12.0f, width - 36.0f - costWidth, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
	Real textY = y + 16.0f + max(28.0f, title.height);
	if (!s_descriptionText.isEmpty())
		textY += page.paragraph(s_descriptionText, x + 18.0f, textY, width - 36.0f, 17.0f, MenuStyle::REGULAR, (Color)0xFFC3CFDA) + REQUIREMENT_GAP;
	if (!s_requirement.isEmpty())
		page.paragraph(s_requirement, x + 18.0f, textY, width - 36.0f, 17.0f, MenuStyle::REGULAR, RED);
}

//-------------------------------------------------------------------------------------------------
// The button that brings the panel back
//-------------------------------------------------------------------------------------------------
void drawOpener(GameWindow *window, WinInstanceData *)
{
	const Page page = getPage();
	const Box box = getBox(window);
	TheDisplay->drawFillRect(box.x, box.y, box.width, box.height, PLATE);
	if (s_openerHilited)
		TheDisplay->drawFillRect(box.x, box.y, box.width, box.height, MenuStyle::FIELD);
	TheDisplay->drawFillRect(box.x, box.y, box.width, page.pixels(3.0f), MenuStyle::ACCENT);
	BattleSigns::draw(page, BattleSigns::UNFOLD, toUnits(page, box.x) + 16.0f, toUnits(page, box.y) + 14.0f, 25.0f, s_openerHilited ? MenuStyle::WHITE : SIGN_COLOR);
}

WindowMsgHandledType openerInput(GameWindow *, UnsignedInt msg, WindowMsgData, WindowMsgData)
{
	switch (msg)
	{
		case GWM_MOUSE_ENTERING:
			s_openerHilited = TRUE;
			return MSG_HANDLED;
		case GWM_MOUSE_LEAVING:
			s_openerHilited = FALSE;
			return MSG_HANDLED;
		case GWM_LEFT_DOWN:
		case GWM_LEFT_DOUBLE_CLICK:
			return MSG_HANDLED;
		case GWM_LEFT_UP:
			ToggleControlBar();
			return MSG_HANDLED;
		default:
			return MSG_IGNORED;
	}
}

WindowMsgHandledType openerSystem(GameWindow *, UnsignedInt msg, WindowMsgData, WindowMsgData)
{
	return msg == GWM_CREATE || msg == GWM_DESTROY ? MSG_HANDLED : MSG_IGNORED;
}

void updateOpener()
{
	const Bool wanted = s_isOn && s_isPutAway && s_windows[W_PARENT]->winIsHidden() && !TheInGameUI->isQuitMenuVisible() && TheInGameUI->getInputEnabled();
	if (!wanted)
	{
		if (s_opener != nullptr)
		{
			TheWindowManager->winDestroy(s_opener);
			s_opener = nullptr;
			s_openerHilited = FALSE;
		}
		return;
	}
	if (s_opener != nullptr)
		return;
	const Page page = getPage();
	s_opener = TheWindowManager->winCreate(nullptr, WIN_STATUS_ENABLED | WIN_STATUS_NO_FOCUS, 0, 0, 10, 10, openerSystem);
	if (s_opener == nullptr)
		return;
	s_opener->winSetInputFunc(openerInput);
	s_opener->winSetDrawFunc(drawOpener);
	page.place(s_opener, MARGIN, down(page, 1006.0f), 58.0f, 50.0f);
}

//-------------------------------------------------------------------------------------------------
// Places
//-------------------------------------------------------------------------------------------------
Arrangement getWantedArrangement()
{
	Arrangement wanted;
	wanted.width = TheDisplay->getWidth();
	wanted.height = TheDisplay->getHeight();
	wanted.low = isLow();
	wanted.content = getContent();
	wanted.commands = 0;
	wanted.upgrades = 0;
	if (wanted.content == COMMANDS)
	{
		for (Int i = 0; i < MAX_COMMANDS; ++i)
		{
			if (isShown(s_commands[i]))
				wanted.commands |= 1 << i;
		}
	}
	else if (wanted.content == PLAYERS)
	{
		for (Int i = 0; i < MAX_PLAYER_BUTTONS; ++i)
		{
			if (isShown(s_players[i]))
				wanted.commands |= 1 << i;
		}
	}
	if (isShown(s_windows[W_QUEUE]))
		wanted.upgrades = 0x100;
	else if (isShown(s_windows[W_UNIT]) && !getSelection().mixed)
	{
		for (Int i = 0; i < MAX_RIGHT_HUD_UPGRADE_CAMEOS; ++i)
		{
			if (isShown(s_upgrades[i]))
				wanted.upgrades |= 1 << i;
		}
	}
	if (TheInGameUI->getAllSelectedDrawables()->empty())
		wanted.upgrades |= 0x200;
	wanted.watchedUnit = wanted.isWatching() && isShown(s_windows[W_UNIT]);
	const Selection selection = getSelection();
	wanted.helper = wanted.content == COMMANDS || wanted.content == NOTHING ? getHelper(selection) : NO_HELPER;
	if (wanted.helper == POWERS)
		findPowerCard(selection.object, wanted.commands != 0);
	else
		closePowerCard();
	wanted.powerCard = s_powerCard.state == PowerCard::NEEDED || s_powerCard.state == PowerCard::UNDER_WAY;
	return wanted;
}

/// The powers of a helper begin at the left, one after the other, with their names if there is room.
void placePowers(const Page &page)
{
	const Real width = getCommandWidth();
	const Real x = PANEL_X + PADDING;
	const Real titleWidth = s_arrangement.helper == SWITCH ? SWITCH_NAME_WIDTH : page.textWidth(MenuText::get(MenuText::PANEL_POWERS), 20.0f, MenuStyle::SEMIBOLD) + 2.0f;
	s_columnLines.clear();
	s_divider = x + titleWidth + PADDING;
	const Real left = s_divider + PADDING;
	Int count = 0;
	for (Int i = 0; i < s_slots; ++i)
		count += s_arrangement.commands >> i & 1;
	const Int columns = (count + 1) / 2;
	const Real room = getRight() - PADDING - left - (s_arrangement.powerCard && count > 0 ? (s_slots > 14 ? CARD_WIDTH : CARD_WIDTH_NARROW) + PADDING : 0.0f);
	const Real cell = room / (Real)max(1, columns);
	s_powerNameWidth = min(POWER_NAME_MAX, cell - width - POWER_NAME_GAP - PADDING);
	if (s_powerNameWidth < POWER_NAME_MIN)
		s_powerNameWidth = 0.0f;
	const Real step = s_powerNameWidth > 0.0f ? width + POWER_NAME_GAP + s_powerNameWidth + PADDING : width + COMMAND_GAP;
	s_powerCardX = count > 0 ? left + (Real)columns * step + PADDING : left;
	Int n = 0;
	for (Int i = 0; i < s_slots; ++i)
	{
		if ((s_arrangement.commands >> i & 1) == 0)
			continue;
		page.place(s_commands[i], left + (Real)(n / 2) * step, down(page, CONTENT_TOP + (Real)(n % 2) * (COMMAND_HEIGHT + COMMAND_GAP)), width, COMMAND_HEIGHT);
		++n;
	}
}

void placeCommands(const Page &page)
{
	if (s_arrangement.helper != NO_HELPER)
	{
		placePowers(page);
		return;
	}
	const Real width = getCommandWidth();
	const Real right = getRight() - PADDING;
	const Int columns = s_slots / 2;
	s_columnLines.clear();
	s_divider = right - (Real)columns * (width + COMMAND_GAP) + COMMAND_GAP - PADDING;
	if (s_arrangement.commands == 0)
		return;

	// Columns without a button are left out, a thin line stands in their place. The right edge never moves.
	Real x[MAX_COMMANDS / 2];
	Real used = 0.0f;
	Int before = -1;
	for (Int i = 0; i < columns; ++i)
	{
		x[i] = -1.0f;
		if ((s_arrangement.commands >> (2 * i) & 3) == 0)
			continue;
		if (before >= 0 && i != before + 1)
		{
			s_columnLines.push_back(used - COMMAND_GAP + (COLUMN_GAP - 1.0f) * 0.5f);
			used += COLUMN_GAP - COMMAND_GAP;
		}
		x[i] = used;
		used += width + COMMAND_GAP;
		before = i;
	}
	const Real left = right - (used - COMMAND_GAP);
	s_divider = left - PADDING;
	for (size_t i = 0; i < s_columnLines.size(); ++i)
		s_columnLines[i] += left;
	for (Int i = 0; i < s_slots; ++i)
	{
		if (x[i / 2] >= 0.0f)
			page.place(s_commands[i], left + x[i / 2], down(page, CONTENT_TOP + (Real)(i % 2) * (COMMAND_HEIGHT + COMMAND_GAP)), width, COMMAND_HEIGHT);
	}
}

void placeCells(const Page &page)
{
	Int columns = 3;
	if (s_arrangement.upgrades < 0x100)
	{
		Int count = 0;
		for (Int i = 0; i < MAX_RIGHT_HUD_UPGRADE_CAMEOS; ++i)
			count += s_arrangement.upgrades >> i & 1;
		columns = (count + 2) / 3;
	}
	// The one who watches has the players at the left, the selected thing goes to the right edge.
	Real x = PANEL_X + PADDING;
	if (s_arrangement.watchedUnit)
	{
		x = getRight() - PADDING - PORTRAIT_WIDTH - (columns > 0 ? 12.0f + (Real)columns * (CELL_WIDTH + CELL_GAP) - CELL_GAP : 0.0f);
		s_divider = x - PADDING;
	}
	const Real cellsX = x + PORTRAIT_WIDTH + 12.0f;
	if (s_arrangement.helper != NO_HELPER)
		park(page, s_windows[W_PORTRAIT]);
	else
		page.place(s_windows[W_PORTRAIT], x, down(page, CONTENT_TOP), PORTRAIT_WIDTH, CONTENT_HEIGHT);
	for (Int i = 0; i < MAX_BUILD_QUEUE_BUTTONS; ++i)
		page.place(s_queue[i], cellsX + (Real)(i % 3) * (CELL_WIDTH + CELL_GAP), down(page, CONTENT_TOP + (Real)(i / 3) * (CELL_HEIGHT + CELL_GAP)), CELL_WIDTH, CELL_HEIGHT);
	if (s_arrangement.upgrades < 0x100)
	{
		Int n = 0;
		for (Int i = 0; i < MAX_RIGHT_HUD_UPGRADE_CAMEOS; ++i)
		{
			if ((s_arrangement.upgrades >> i & 1) == 0)
			{
				park(page, s_upgrades[i]);
				continue;
			}
			page.place(s_upgrades[i], cellsX + (Real)(n % columns) * (CELL_WIDTH + CELL_GAP), down(page, CONTENT_TOP + (Real)(n / columns) * (CELL_HEIGHT + CELL_GAP)), CELL_WIDTH, CELL_HEIGHT);
			++n;
		}
	}
	s_wordsX = columns > 0 ? cellsX + (Real)columns * (CELL_WIDTH + CELL_GAP) - CELL_GAP + 18.0f : x + PORTRAIT_WIDTH + 18.0f;
}

void placeOthers(const Page &page)
{
	const Real left = s_divider + PADDING;
	const Real right = getRight() - PADDING;
	const Real top = down(page, CONTENT_TOP);
	const Real commandWidth = getCommandWidth();

	page.place(s_windows[W_BEACON_LABEL], left, top - 4.0f, right - left, 26.0f);
	page.place(s_windows[W_BEACON_TEXT], left, top + 27.0f, right - left, 44.0f);
	page.place(s_windows[W_BEACON_CLEAR], left, top + 84.0f, 220.0f, 44.0f);
	page.place(s_windows[W_BEACON_DELETE], left + 232.0f, top + 84.0f, 220.0f, 44.0f);

	page.place(s_windows[W_BUILDING_CANCEL], right - commandWidth, top, commandWidth, COMMAND_HEIGHT);
	page.place(s_windows[W_BUILDING_TEXT], left, top, 10.0f, 10.0f);
	page.place(s_windows[W_TIMER_BUTTON], right - commandWidth, top, commandWidth, COMMAND_HEIGHT);
	page.place(s_windows[W_TIMER_BAR], left, top, 10.0f, 10.0f);
	page.place(s_windows[W_TIMER_TEXT], left, top, 10.0f, 10.0f);

	const Real start = PANEL_X + PADDING;
	const Real end = s_arrangement.watchedUnit ? s_divider - PADDING : right;
	const Int columns = s_arrangement.commands >> 4 != 0 ? 4 : 2;	// up to four players have more room
	const Real cell = (end - start - (Real)(columns - 1) * 10.0f) / (Real)columns;
	for (Int i = 0; i < MAX_PLAYER_BUTTONS; ++i)
	{
		const Real x = start + (Real)(i % columns) * (cell + 10.0f);
		page.place(s_players[i], x, top + (Real)(i / columns) * 69.0f, cell, 59.0f);
		page.place(s_playerTexts[i], x, top, 1.0f, 1.0f);	// its text is drawn with the button
	}

	const Real words = start + PORTRAIT_WIDTH + 24.0f;
	page.place(s_windows[W_PLAYER_PORTRAIT], start, top, PORTRAIT_WIDTH, CONTENT_HEIGHT);
	page.place(s_windows[W_PLAYER_FLAG], start, top, PORTRAIT_WIDTH, CONTENT_HEIGHT);
	page.place(s_windows[W_PLAYER_NAME], words, top - 3.0f, end - words - 180.0f, 34.0f);
	page.place(s_windows[W_PLAYER_BACK], end - 160.0f, top, 160.0f, 44.0f);
	const Real column = (end - words) / 4.0f;
	static const WindowId labels[4] = { W_LABEL_UNITS, W_LABEL_BUILDINGS, W_LABEL_KILLED, W_LABEL_LOST };
	static const WindowId counts[4] = { W_COUNT_UNITS, W_COUNT_BUILDINGS, W_COUNT_KILLED, W_COUNT_LOST };
	for (Int i = 0; i < 4; ++i)
	{
		page.place(s_windows[labels[i]], words + (Real)i * column, top + 58.0f, column - 12.0f, 24.0f);
		page.place(s_windows[counts[i]], words + (Real)i * column, top + 84.0f, column - 12.0f, 40.0f);
	}
}

void placeAll()
{
	const Page page = getPage();
	const Bool low = s_arrangement.low;
	const Real barTop = low ? BAR_TOP_LOW : BAR_TOP;
	const Real top = low ? BAR_TOP_LOW - EMBLEM_SIZE * 0.5f : MAP_TOP - 6.0f;
	const Real right = getRight();
	const Real axis = getAxis();
	// first the windows that hold the others, a place is relative to the holder
	page.place(s_windows[W_PARENT], 0.0f, down(page, top), page.width(), 1080.0f - top);

	const Real smallY = low ? BAR_TOP_LOW + 3.0f : MAP_TOP;
	for (Int i = 0; i < ARRAY_SIZE(s_smallButtons); ++i)
	{
		if (low)
			page.place(s_windows[s_smallButtons[i]], MARGIN + (Real)i * 58.0f, down(page, smallY), 58.0f, 59.0f);
		else
			page.place(s_windows[s_smallButtons[i]], COLUMN_X, down(page, smallY + (Real)i * SMALL_HEIGHT), COLUMN_WIDTH, SMALL_HEIGHT);
	}

	page.place(s_windows[W_MONEY], PANEL_X, down(page, barTop), 204.0f, BAR_HEIGHT);
	page.place(s_windows[W_ENERGY], PANEL_X + 205.0f, down(page, barTop), getHalf() - 205.0f - 62.0f, BAR_HEIGHT);
	page.place(s_windows[W_EXPERIENCE], axis - 62.0f, down(page, barTop), right - POINTS_WIDTH - axis + 62.0f, BAR_HEIGHT);
	page.place(s_windows[W_POINTS], right - POINTS_WIDTH, down(page, barTop + 3.0f), POINTS_WIDTH, BAR_HEIGHT - 3.0f);
	park(page, s_windows[W_EXPERIENCE_FRAME]);
	park(page, s_windows[W_CLOCK]);

	// Clicks go to the ground everywhere but on the plates.
	page.place(s_blockers[1], axis - 48.0f, down(page, barTop - 46.0f), 96.0f, 46.0f);
	if (low)
	{
		page.place(s_blockers[0], MARGIN, down(page, barTop), right - MARGIN, BAR_HEIGHT);
		park(page, s_blockers[2]);
		park(page, s_windows[W_MAP]);
		park(page, s_windows[W_CENTER]);
		park(page, s_windows[W_LEFT]);
		return;
	}
	page.place(s_blockers[0], MARGIN, down(page, MAP_TOP), PANEL_X - MARGIN, BOTTOM - MAP_TOP);
	page.place(s_blockers[2], PANEL_X, down(page, barTop), right - PANEL_X, BAR_HEIGHT);
	page.place(s_windows[W_MAP], MARGIN, down(page, MAP_TOP), MAP_SIZE, MAP_SIZE);

	placeCells(page);
	const Bool isWatching = s_arrangement.isWatching();
	const Real blockHeight = BOTTOM - BLOCK_TOP;
	{
		// where the block is divided depends on the commands, and they need the place of their holder first
		Real x = PANEL_X;
		const Real end = s_arrangement.watchedUnit ? s_divider : right;
		if (!isWatching)
		{
			placeCommands(page);
			x = s_divider;
		}
		page.place(s_windows[W_CENTER], x, down(page, BLOCK_TOP), end - x, blockHeight);
		static const WindowId inCenter[] = { W_COMMANDS, W_BEACONS, W_BUILDING, W_TIMER, W_PLAYERS, W_PLAYER };
		for (Int i = 0; i < ARRAY_SIZE(inCenter); ++i)
			page.place(s_windows[inCenter[i]], x, down(page, BLOCK_TOP), end - x, blockHeight);
		if (!isWatching)
			placeCommands(page);
	}
	if (isWatching && !s_arrangement.watchedUnit)
		park(page, s_windows[W_LEFT]);
	else
	{
		const Real x = isWatching ? s_divider : PANEL_X;
		const Real width = isWatching ? right - s_divider : s_divider - PANEL_X;
		page.place(s_windows[W_LEFT], x, down(page, BLOCK_TOP), width, blockHeight);
		page.place(s_windows[W_QUEUE], x, down(page, BLOCK_TOP), width, blockHeight);
		page.place(s_windows[W_UNIT], x, down(page, BLOCK_TOP), width, blockHeight);
		placeCells(page);
	}
	placeOthers(page);
}

void findBlockers()
{
	Int count = 0;
	for (GameWindow *child = s_windows[W_PARENT]->winGetChild(); child != nullptr && count < BLOCKER_COUNT; child = child->winGetNext())
	{
		if (child->winGetInputFunc() == GameWinBlockInput && child->winGetWindowId() != s_windows[W_CENTER]->winGetWindowId()
			&& child != s_windows[W_ENERGY] && child != s_windows[W_EXPERIENCE] && child != s_windows[W_EXPERIENCE_FRAME] && child != s_windows[W_LEFT])
			s_blockers[count++] = child;
	}
}

/// FALSE: this control bar misses a window that the panel cannot do without.
Bool findWindows()
{
	for (Int i = 0; i < WINDOW_COUNT; ++i)
	{
		s_windows[i] = find(s_names[i]);
		if (s_windows[i] == nullptr && i != W_CLOCK)
			return FALSE;
	}
	for (Int i = 0; i < BLOCKER_COUNT; ++i)
		s_blockers[i] = nullptr;
	findBlockers();
	s_slots = 14;
	for (Int i = 0; i < MAX_COMMANDS; ++i)
	{
		s_commands[i] = findNumbered("ButtonCommand%02d", i + 1);
		if (s_commands[i] != nullptr && i >= 14)
			s_slots = MAX_COMMANDS;
	}
	for (Int i = 0; i < MAX_BUILD_QUEUE_BUTTONS; ++i)
	{
		s_queue[i] = findNumbered("ButtonQueue%02d", i + 1);
		if (s_queue[i] == nullptr)
			return FALSE;
	}
	for (Int i = 0; i < MAX_RIGHT_HUD_UPGRADE_CAMEOS; ++i)
	{
		s_upgrades[i] = findNumbered("UnitUpgrade%d", i + 1);
		if (s_upgrades[i] == nullptr)
			return FALSE;
	}
	for (Int i = 0; i < MAX_PLAYER_BUTTONS; ++i)
	{
		s_players[i] = findNumbered("ButtonPlayer%d", i);
		s_playerTexts[i] = findNumbered("StaticTextPlayer%d", i);
		if (s_players[i] == nullptr || s_playerTexts[i] == nullptr)
			return FALSE;
	}
	return TRUE;
}

template <Int COUNT> void saveAll(GameWindow *(&windows)[COUNT])
{
	for (Int i = 0; i < COUNT; ++i)
		save(s_saved, windows[i]);
}

template <Int COUNT> void setAllDraw(GameWindow *(&windows)[COUNT], GameWinDrawFunc draw)
{
	for (Int i = 0; i < COUNT; ++i)
		setDraw(windows[i], draw);
}

void setDrawing()
{
	setDraw(s_windows[W_BACK], drawBack);
	setDraw(s_windows[W_FRONT], drawFront);
	setDraw(s_windows[W_LEFT], drawLeft);
	setDraw(s_windows[W_PORTRAIT], drawUnitPicture);
	setDraw(s_windows[W_POINTS], drawPoints);
	for (Int i = 0; i < ARRAY_SIZE(s_smallButtons); ++i)
		setDraw(s_windows[s_smallButtons[i]], drawSmallButton);
	static const WindowId silent[] = { W_EXPERIENCE, W_EXPERIENCE_FRAME, W_MONEY, W_ENERGY, W_CLOCK, W_QUEUE, W_UNIT, W_BUILDING_TEXT, W_TIMER_BAR, W_TIMER_TEXT, W_PLAYER_PORTRAIT };
	for (Int i = 0; i < ARRAY_SIZE(silent); ++i)
		setDraw(s_windows[silent[i]], drawNothing);
	setAllDraw(s_commands, drawCommand);
	setAllDraw(s_queue, drawQueue);
	setAllDraw(s_upgrades, drawUnitPicture);
	setAllDraw(s_players, drawPlayerButton);
	setAllDraw(s_playerTexts, drawNothing);
	setDraw(s_windows[W_BUILDING_CANCEL], drawCommand);
	setDraw(s_windows[W_TIMER_BUTTON], drawCommand);

	setDraw(s_windows[W_BEACON_LABEL], drawLabel);
	MenuStyle::dress(s_windows[W_BEACON_TEXT], MenuStyle::ENTRY);
	MenuStyle::dress(s_windows[W_BEACON_CLEAR], MenuStyle::BUTTON).title = MenuText::get(MenuText::PANEL_BEACON_CLEAR);
	MenuStyle::dress(s_windows[W_BEACON_DELETE], MenuStyle::BUTTON).title = MenuText::get(MenuText::PANEL_BEACON_DELETE);
	MenuStyle::getLook(s_windows[W_BEACON_CLEAR])->size = 18.0f;
	MenuStyle::getLook(s_windows[W_BEACON_DELETE])->size = 18.0f;

	setDraw(s_windows[W_PLAYER_FLAG], drawFlag);
	setDraw(s_windows[W_PLAYER_NAME], drawName);
	MenuStyle::Look &back = MenuStyle::dress(s_windows[W_PLAYER_BACK], MenuStyle::BUTTON);
	back.title = MenuText::get(MenuText::BACK);
	back.size = 18.0f;
	static const WindowId labels[] = { W_LABEL_BUILDINGS, W_LABEL_UNITS, W_LABEL_LOST, W_LABEL_KILLED };
	static const WindowId counts[] = { W_COUNT_BUILDINGS, W_COUNT_UNITS, W_COUNT_LOST, W_COUNT_KILLED };
	for (Int i = 0; i < 4; ++i)
	{
		setDraw(s_windows[labels[i]], drawLabel);
		setDraw(s_windows[counts[i]], drawCount);
	}
}

}	// namespace

Int getRankCount()
{
	return max(1, min(TheGameLogic->getRankLevelLimit(), TheRankInfoStore->getRankLevelCount()));
}

Int getRankPercent()
{
	return getRank(ThePlayerList->getLocalPlayer()).percent;
}

static MenuText::Id getForm(Int count, MenuText::Id one, MenuText::Id few, MenuText::Id many)
{
	const Int ones = count % 10;
	const Int tens = count % 100;
	if (ones == 1 && tens != 11)
		return one;
	return ones >= 2 && ones <= 4 && (tens < 12 || tens > 14) ? few : many;
}

UnicodeString makeCost(Int points)
{
	UnicodeString text;
	text.format(MenuText::get(getForm(points, MenuText::PANEL_COST_ONE, MenuText::PANEL_COST_FEW, MenuText::PANEL_COST_MANY)), points);
	return text;
}

void drawPicture(const MenuStyle::Page &page, const Image *image, Real x, Real y, Real width, Real height, Real darkness, Bool gray)
{
	const Int left = page.pixelX(x);
	const Int top = page.pixelY(y);
	const Int right = page.pixelX(x + width);
	const Int bottom = page.pixelY(y + height);
	if (image == nullptr)
		return;
	TheDisplay->drawImage(getCutImage(image, right - left, bottom - top), left, top, right, bottom, MenuStyle::WHITE,
		gray ? Display::DRAW_IMAGE_GRAYSCALE : Display::DRAW_IMAGE_ALPHA);
	if (darkness > 0.0f)
		TheDisplay->drawFillRect(left, top, right - left, bottom - top, MenuStyle::fade((Color)0xFF060C14, darkness));
}

void drawEmblem(const MenuStyle::Page &page, Real x, Real y, Real size, const Player *player)
{
	page.icon(MenuStyle::ICON_DISC, x - size * 0.5f, y - size * 0.5f, size, size, DISC);
	BattleSigns::drawRing(page, x, y, size, 8.0f, 1.0f, (Color)0xFF343F4A);
	if (player == nullptr)
	{
		// somebody who only watches has no side
		const Real eye = size * 0.42f;
		BattleSigns::draw(page, BattleSigns::SPOTTED, x - eye * 0.5f, y - eye * 0.5f, eye, MenuStyle::TEXT);
		return;
	}
	BattleSigns::drawRing(page, x, y, size, 8.0f, (Real)getRank(player).percent / 100.0f, MenuStyle::ACCENT);
	page.image(getEmblem(player), x - size * 0.35f, y - size * 0.28f, size * 0.7f, size * 0.56f, TRUE);
}

void drawPointsField(const MenuStyle::Page &page, Real x, Real y, Real width, Real height, Int points, Bool hilited)
{
	if (points <= 0)
	{
		page.fill(x, y, width, height, hilited ? MenuStyle::FIELD : PLACE);
		if (points == 0)
			page.text(MenuText::get(MenuText::RANK_NO_POINTS), x, y, width, height, 18.0f, MenuStyle::REGULAR, hilited ? MenuStyle::TEXT : (Color)0xFF7F8F9D, MenuStyle::CENTER);
		return;
	}
	page.fill(x, y - 3.0f, width, height + 3.0f, hilited ? MenuStyle::ACCENT_HOVER : MenuStyle::ACCENT);
	const UnicodeString number = makeText(points);
	const UnicodeString word = MenuText::get(getForm(points, MenuText::PANEL_POINT_ONE, MenuText::PANEL_POINT_FEW, MenuText::PANEL_POINT_MANY));
	const Real numberWidth = page.textWidth(number, 34.0f, MenuStyle::SEMIBOLD);
	const Real wordWidth = min(width - numberWidth - 20.0f, page.textWidth(word, 19.0f, MenuStyle::SEMIBOLD) + 2.0f);
	const Real left = x + (width - numberWidth - 9.0f - wordWidth) * 0.5f;
	page.text(number, left, y - 1.0f, numberWidth + 4.0f, height, 34.0f, MenuStyle::SEMIBOLD, MenuStyle::ACCENT_TEXT);
	page.text(word, left + numberWidth + 9.0f, y + 1.0f, wordWidth, height, 19.0f, MenuStyle::SEMIBOLD, MenuStyle::ACCENT_TEXT);
}

//-------------------------------------------------------------------------------------------------
Bool isWanted()
{
	return TheGlobalData != nullptr && TheGlobalData->m_newBattlePanel && MenuStyle::isActive();
}

Bool isOn()
{
	return s_isOn;
}

void putOn()
{
	if (s_isOn || !isWanted() || TheControlBar == nullptr || TheWindowManager == nullptr || !findWindows())
		return;
	s_saved.clear();
	saveAll(s_windows);
	saveAll(s_blockers);
	saveAll(s_commands);
	saveAll(s_queue);
	saveAll(s_upgrades);
	saveAll(s_players);
	saveAll(s_playerTexts);
	setDrawing();
	s_isOn = TRUE;
	arrange();
	arrangeShortcuts();
}

void takeOff()
{
	if (!s_isOn)
		return;
	s_isOn = FALSE;
	s_isPutAway = FALSE;
	updateOpener();
	restore(s_saved);
	restore(s_savedShortcuts);
	BattlePoints::forget();
	s_descriptionName = s_descriptionCost = nullptr;
}

void arrange()
{
	if (!s_isOn)
		return;
	s_arrangement = getWantedArrangement();
	placeAll();
}

void update()
{
	if (TheControlBar == nullptr || TheGlobalData->m_headless)
		return;
	if (isWanted() != s_isOn && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() && !TheInGameUI->isQuitMenuVisible())
	{
		GameWindow *parent = find("ControlBarParent");
		if (parent != nullptr && !parent->winIsHidden() && TheControlBar->isStill())
		{
			if (s_isOn)
				takeOff();
			else
				putOn();
			TheControlBar->switchControlBarStage(CONTROL_BAR_STAGE_DEFAULT);
		}
	}
	if (!s_isOn)
		return;
	const Arrangement wanted = getWantedArrangement();
	if (!(wanted == s_arrangement))
	{
		s_arrangement = wanted;
		placeAll();
	}
	updateCountdowns();
	updateOpener();
}

void setPutAway(Bool isPutAway)
{
	s_isPutAway = isPutAway;
}

void arrangeShortcuts()
{
	GameWindow *parent = TheControlBar->getSpecialPowerShortcutParent();
	if (!s_isOn || parent == nullptr || !s_savedShortcuts.empty())
		return;
	const Page page = getPage();
	// on narrow screens the panel needs the whole width, then they stand over it
	const Real x = page.width() - MARGIN - SHORTCUT_WIDTH;
	const Real bottom = down(page, x < getRight() + 12.0f ? BAR_TOP - 16.0f : BOTTOM);
	save(s_savedShortcuts, parent);
	const Real height = (Real)MAX_SPECIAL_POWER_SHORTCUTS * SHORTCUT_STEP;
	page.place(parent, x, bottom - height, SHORTCUT_WIDTH + MARGIN, height);
	parent->winSetDrawFunc(drawNothing);
	for (Int i = 0; i < MAX_SPECIAL_POWER_SHORTCUTS; ++i)
	{
		GameWindow *frame = TheControlBar->getSpecialPowerShortcutFrame(i);
		GameWindow *button = TheControlBar->getSpecialPowerShortcutButton(i);
		const Real y = bottom - SHORTCUT_HEIGHT - (Real)i * SHORTCUT_STEP;
		if (frame != nullptr)
		{
			save(s_savedShortcuts, frame);
			frame->winSetDrawFunc(drawNothing);
			page.place(frame, x, y, SHORTCUT_WIDTH, SHORTCUT_HEIGHT);
		}
		if (button != nullptr)
		{
			save(s_savedShortcuts, button);
			button->winSetDrawFunc(drawShortcut);
			page.place(button, x, y, SHORTCUT_WIDTH, SHORTCUT_HEIGHT);
		}
	}
}

void forgetShortcuts()
{
	s_savedShortcuts.clear();
	for (Int i = 0; i < MAX_SPECIAL_POWER_SHORTCUTS; ++i)
		s_countdowns[i].command = nullptr;
}

void arrangeDescription(GameWindow *description, const UnicodeString &requirement)
{
	if (description == nullptr || !MenuStyle::isActive())
		return;
	s_descriptionName = TheWindowManager->winGetWindowFromId(description, NAMEKEY("ControlBarPopupDescription.wnd:StaticTextName"));
	s_descriptionCost = TheWindowManager->winGetWindowFromId(description, NAMEKEY("ControlBarPopupDescription.wnd:StaticTextCost"));
	GameWindow *text = TheWindowManager->winGetWindowFromId(description, NAMEKEY("ControlBarPopupDescription.wnd:StaticTextDescription"));
	if (s_descriptionName == nullptr || s_descriptionCost == nullptr || text == nullptr)
		return;
	description->winSetDrawFunc(drawDescription);
	s_descriptionName->winSetDrawFunc(drawNothing);
	s_descriptionCost->winSetDrawFunc(drawNothing);
	text->winSetDrawFunc(drawNothing);

	// the text ends with what is missing, which has a color of its own
	s_descriptionText = GadgetStaticTextGetText(text);
	s_requirement.clear();
	const Int start = s_descriptionText.getLength() - requirement.getLength();
	if (!requirement.isEmpty() && start >= 0 && wcscmp(s_descriptionText.str() + start, requirement.str()) == 0)
	{
		s_requirement = requirement;
		s_descriptionText.truncateTo(start);
	}
	while (!s_descriptionText.isEmpty() && s_descriptionText.getCharAt(s_descriptionText.getLength() - 1) == L'\n')
		s_descriptionText.truncateTo(s_descriptionText.getLength() - 1);

	const Page page = getPage();
	Real height = 32.0f + max(28.0f, getDescriptionTitle(page).height);
	if (!s_descriptionText.isEmpty())
		height += page.paragraphHeight(s_descriptionText, DESCRIPTION_WIDTH - 36.0f, 17.0f, MenuStyle::REGULAR);
	if (!s_requirement.isEmpty())
		height += page.paragraphHeight(s_requirement, DESCRIPTION_WIDTH - 36.0f, 17.0f, MenuStyle::REGULAR) + (s_descriptionText.isEmpty() ? 0.0f : REQUIREMENT_GAP);
	Real x, bottom;
	if (s_isOn)
	{
		GameWindow *shortcuts = TheControlBar->getSpecialPowerShortcutParent();
		const Real right = shortcuts != nullptr && !shortcuts->winIsHidden() ? min(getRight(), page.width() - MARGIN - SHORTCUT_WIDTH - 12.0f) : getRight();
		x = right - DESCRIPTION_WIDTH;
		bottom = down(page, (isLow() ? BAR_TOP_LOW : BAR_TOP) - 14.0f);
	}
	else
	{
		// over the metal panel, which may be on its way down
		x = MARGIN;
		bottom = page.height() * OLD_PANEL_TOP;
		GameWindow *marker = find("BackgroundMarker");
		if (marker != nullptr)
		{
			ICoord2D usual, current;
			TheControlBar->getBackgroundMarkerPos(&usual.x, &usual.y);
			marker->winGetScreenPosition(&current.x, &current.y);
			bottom = min(page.height() - MARGIN, bottom + toUnits(page, current.y - usual.y));
		}
	}
	page.place(description, x, bottom - height, DESCRIPTION_WIDTH, height);
	if (description->winIsHidden())
		description->winBringToTop();
}

void forget()
{
	s_isOn = FALSE;
	s_isPutAway = FALSE;
	s_saved.clear();
	forgetShortcuts();
	closePowerCard();
	BattlePoints::forget();
	s_descriptionName = s_descriptionCost = nullptr;
	s_opener = nullptr;
	for (Int i = 0; i < WINDOW_COUNT; ++i)
		s_windows[i] = nullptr;
}

void freeResources()
{
	for (CutMap::iterator it = s_cutImages.begin(); it != s_cutImages.end(); ++it)
		deleteInstance(it->second);
	s_cutImages.clear();
	s_keys.clear();
	s_descriptions.clear();
	s_switches.clear();
	s_descriptionText.clear();
	s_requirement.clear();
	BattleSigns::freeResources();
}

}
