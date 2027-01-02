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

// TheSuperHackers @feature DarBaala 28/12/2026 The look of the menus: one set of drawing pieces and one layout for every screen.
// The windows of the layout files (*.wnd), their names and their handlers stay. A screen puts them to their new places with a
// Page and gives each one a Look, which replaces only its drawing. Both games look the same, only the logo is another one.
//
// All measures are units of a page of 1920 x 1080. The page has one scale for both directions, so shapes keep their
// proportions on every screen; a wider or higher screen only has more units. Edges are rounded to whole pixels.
//
// How to use it:
// - Scale: make a Page where you draw or place, it is cheap and always fits the current screen: `const MenuStyle::Page page;`.
//   All numbers are units, from the left upper corner of the page; page.width() and page.height() are the right and lower edge.
//   Blocks over a battle need less width than a menu: Page(0.0f, 1200.0f) keeps their text readable on small screens.
// - Font: never ask for one. page.text() and page.paragraph() take the size in units and a Weight, the font is Segoe UI, sharp
//   at each size, with Russian letters. textWidth() and paragraphHeight() measure before drawing. The strings are kept between
//   the frames, so a text may be given anew each frame; a text that changes all the time (a clock) is fine too.
// - Colors: only the ones below. ACCENT marks what is chosen or the main action, one per screen; WHITE titles, TEXT text,
//   TEXT_SOFT and TEXT_DIM hints; fade() for a part of the opacity. Contra has the same colors.
// - Under the mouse: a line gets page.glowLine(), the yellow light from the left; a button a yellow edge below. What is chosen
//   looks different: a short bar and a heavier text, or a white field.
// - Glass block: page.glass(), the dark plate behind a list or a group; page.shade() darkens the whole screen.
// - Own picture without windows: call the drawing functions of Page from a draw function, for example the one of InGameUI.
// - Screen from a layout file: Page::placeFullScreen(parent), dress(parent, PAGE).paint = <your picture>, hideAll(parent), then
//   for each control you use: page.place(), dress(), winHide(FALSE). Take controls out of old frames with winSetParent() and
//   winSetOwner(), so that they stand where you place them and still send their messages to the screen.
//   A dressed control draws itself with the scale of the menus (a page of 1920), also when it was placed with another one.
// - List: dress(listbox, LIST) after page.place(). Its lines and columns are filled with the GadgetListBox functions as ever.
// - Message box: use MessageBoxYesNo(), MessageBoxOk() and so on as ever, not an own window.
// - Texts: MenuText.h, Russian and English in one table.
// - Without a picture (headless) isActive() is FALSE; dress nothing then.

#pragma once

#include "Lib/BaseType.h"
#include "Common/UnicodeString.h"
#include "GameClient/Color.h"

class GameWindow;
class Image;

namespace MenuStyle
{
	// Colors of all menus.
	static const Color WHITE = (Color)0xFFFFFFFF;
	static const Color TEXT = (Color)0xFFDFE7EE;
	static const Color TEXT_SOFT = (Color)0xFFB4C2CF;
	static const Color TEXT_DIM = (Color)0xFF9FB0C0;
	static const Color ACCENT = (Color)0xFFFFB52E;
	static const Color ACCENT_HOVER = (Color)0xFFFFD078;
	static const Color ACCENT_TEXT = (Color)0xFF14100A;
	static const Color SHADE = (Color)0xFF060C14;
	static const Color LINE = (Color)0x24FFFFFF;
	static const Color FIELD = (Color)0x1FFFFFFF;
	static const Color FIELD_HOVER = (Color)0x33FFFFFF;
	static const Color GLASS = (Color)0xF208101A;
	static const Color LIST_BACK = (Color)0xFF1A2430;
	/// The same color with this part of its opacity.
	Color fade(Color color, Real opacity);

	enum Weight { LIGHT, REGULAR, SEMIBOLD, WEIGHT_COUNT };
	enum Align { LEFT, CENTER, RIGHT };
	enum Icon { ICON_CHEVRON_DOWN, ICON_CHEVRON_RIGHT, ICON_CHECK, ICON_SHADE, ICON_DISC, ICON_RING, ICON_GLOW, ICON_FADE, ICON_HEART, ICON_COUNT };

	/// Own pictures with colors, part of the exe (GeneralsMD/Code/Main/Pictures, RTS.RC). The same in both games.
	enum Picture
	{
		PICTURE_VICTORY, PICTURE_DEFEAT,
		PICTURE_UNITS_BUILT, PICTURE_UNITS_LOST, PICTURE_UNITS_DESTROYED,
		PICTURE_BUILDINGS_BUILT, PICTURE_BUILDINGS_LOST, PICTURE_BUILDINGS_DESTROYED, PICTURE_RESOURCES,
		PICTURE_LOGO,						///< NMTEG GAMES, 568 x 150, made from logo.svg
		PICTURE_COUNT
	};

	/// FALSE without a picture (headless): then no window is touched.
	Bool isActive();

	static const Real PAGE_WIDTH = 1920.0f;
	static const Real PAGE_HEIGHT = 1080.0f;

	/// How a name fits into its place, see Page::fitName.
	struct FittedName
	{
		UnicodeString text;
		Real size;
		Real height;			///< of all lines together
		Bool isOneLine;
		Bool isWhole;			///< nothing was cut off
	};

	class Page
	{
	public:
		/// maxWidth: a page that is not wider than this stands in the middle of the screen. 0: from the left to the right edge.
		/// minWidth: so many units always fit into the width of the screen. Fewer units are bigger on small screens.
		explicit Page(Real maxWidth = 0.0f, Real minWidth = PAGE_WIDTH);

		Real width() const { return m_width; }
		Real height() const { return m_height; }
		Int pixelX(Real x) const;
		Int pixelY(Real y) const;
		/// A length in pixels, at least one.
		Int pixels(Real length) const;

		void place(GameWindow *window, Real x, Real y, Real width, Real height) const;
		/// Where the window stands, in units of this page. Of a drop-down list only its field, also while the list is open.
		void getPlace(GameWindow *window, Real &x, Real &y, Real &width, Real &height) const;
		/// The window covers the whole screen.
		static void placeFullScreen(GameWindow *window);

		void fill(Real x, Real y, Real width, Real height, Color color) const;
		/// The dark plate behind a list or a group.
		void glass(Real x, Real y, Real width, Real height, Real opacity = 1.0f) const;
		/// A line of one pixel (two from 4K on).
		void line(Real x, Real y, Real width, Color color) const;
		void frame(Real x, Real y, Real width, Real height, Real thickness, Color color) const;
		void icon(Icon icon, Real x, Real y, Real width, Real height, Color color) const;
		/// Keeps the proportions of the picture: it fits into the box, at its left upper corner or in its middle.
		void image(const Image *image, Real x, Real y, Real width, Real height, Bool centered) const;
		/// In the middle of the box, with its proportions. It is made for each size once, so it is sharp at every resolution.
		void picture(Picture picture, Real x, Real y, Real width, Real height, Real opacity = 1.0f) const;
		/// A soft light, strongest in its middle.
		void glow(Real centerX, Real centerY, Real width, Real height, Color color) const;
		/// The line under the mouse: a yellow bar at its left edge and a light that ends at its right edge.
		void glowLine(Real x, Real y, Real width, Real height, Real opacity = 1.0f) const;
		/// One line, in the middle of the height. Too long text ends with three dots. Returns the width of the drawn text.
		Real text(const UnicodeString &text, Real x, Real y, Real width, Real height, Real size, Weight weight, Color color, Align align = LEFT) const;
		/// Several lines from y down. Returns their height.
		Real paragraph(const UnicodeString &text, Real x, Real y, Real width, Real size, Weight weight, Color color) const;
		Real paragraphHeight(const UnicodeString &text, Real width, Real size, Weight weight) const;
		Real textWidth(const UnicodeString &text, Real size, Weight weight) const;
		/// A name that should be seen whole: first smaller letters (down to smallestLine), then more lines (down to smallest) as far as
		/// room lets them, and only then it is cut, after a word. lineHeight: of the place of a single line.
		FittedName fitName(const UnicodeString &name, Real width, Real lineHeight, Real room, Real size, Real smallestLine, Real smallest, Weight weight) const;
		void drawName(const FittedName &name, Real x, Real y, Real width, Weight weight, Color color) const;
		/// Darkens the whole screen.
		void shade(Real opacity) const;
		/// Darkens the left part of the screen, so that the scene behind the main menu stays visible on the right.
		void shadeLeft() const;

	private:
		Real m_scale;
		Real m_width;
		Real m_height;
		Real m_left; ///< pixels
	};

	enum Kind
	{
		NONE,						///< draws nothing, but works
		PAGE,						///< the background of a screen: only paint
		MENU_ITEM,			///< a big line of the main list. selected: the yellow bar. arrow: a list opens beside it
		SIDE_ITEM,			///< a line of the list beside it, with a hint under the title
		PRIMARY,				///< the yellow button. With a hint the title stands left and the hint right
		BUTTON,
		HEART_BUTTON,		///< a dark button over the scene with a yellow heart before the title, all yellow under the mouse
		LINK,						///< a button that is only text
		SEGMENT,				///< one of several names, selected: the current one
		COMBO,					///< a drop-down list with its text field, button and list
		COMBO_CELL,			///< the same in a table: quieter, and only a value while it cannot be used. paint draws the value then
		SWITCH,					///< a check box over a whole line: title and hint left, the switch right
		SWITCH_SMALL,		///< the same, smaller and without On and Off
		SLIDER,
		SLIDER_SMALL,
		ENTRY,					///< a text field
		LIST,
		PROGRESS,				///< a progress bar
	};

	struct Look
	{
		Look() : kind(NONE), size(0.0f), weight(REGULAR), align(LEFT), selected(FALSE), arrow(FALSE), quiet(FALSE), still(FALSE), paint(nullptr), value(nullptr), hover(0.0f), hoverTime(0) {}

		Kind kind;
		UnicodeString title;	///< empty: the text of the window
		UnicodeString hint;		///< ENTRY: shown while the field is empty
		Real size;						///< of the text, 0: the usual one of the kind
		Weight weight;
		Align align;
		Bool selected;
		Bool arrow;
		Bool quiet;						///< COMBO: only its text field, there is nothing to choose from. SIDE_ITEM: not one of the choices (Back): gray, with a line above. SWITCH: without On and Off.
													///< LIST: a chat, only the [name] has the color of the line. COMBO_CELL: without the field behind the value
		Bool still;						///< LIST: the text of the line under the mouse stays exactly in its column, for a table with titles
		void (*paint)(GameWindow *window, const Page &page);	///< PAGE: the picture. Others: drawn over the control
		UnicodeString (*value)(Int position);									///< sliders: the text of the value, null: percent of the range
		Real hover;						///< the drawing keeps it: 0 to 1 while the mouse comes
		UnsignedInt hoverTime;
	};

	/// Gives the window (and its parts) this look and returns it for the details. Call it after the window has its place.
	Look &dress(GameWindow *window, Kind kind);
	/// The look of a dressed window, null for all others.
	Look *getLook(GameWindow *window);
	/// The lines of a dressed list are so high. Before the list is filled.
	void setRowHeight(GameWindow *list, Real height);
	/// Other columns than in the layout file, in percent of the width. Empties the list.
	void setColumns(GameWindow *list, const Int *percent, Int count);
	/// A HEART_BUTTON with this title is so wide.
	Real getHeartButtonWidth(const Page &page, const UnicodeString &title);
	/// The button of this name in the window, made when the layout file has none. Its clicks go to the window.
	GameWindow *createButton(GameWindow *parent, const char *name);
	GameWindow *createCheckBox(GameWindow *parent, const char *name);
	GameWindow *createSlider(GameWindow *parent, const char *name, Int minValue, Int maxValue);
	/// A drop-down list without text field, for at most maxLines lines.
	GameWindow *createComboBox(GameWindow *parent, const char *name, Int maxLines);
	GameWindow *createEntry(GameWindow *parent, const char *name, Int maxLetters);
	GameWindow *createList(GameWindow *parent, const char *name, Int maxLines);
	/// Changes the hint of a dressed window.
	void setHint(GameWindow *window, const UnicodeString &hint);
	/// Hides everything in the window.
	void hideAll(GameWindow *parent);
	/// The logo of the current game.
	const Image *getLogo();
	/// A picture of the exe by its name, stretched to this size in pixels. nullptr: not there or damaged. It is not kept: the caller
	/// gives it back with TheDisplay->freeMaskImage.
	Image *createPicture(const char *name, Int width, Int height);

	/// Before the fonts and the display go.
	void shutdown();
}
