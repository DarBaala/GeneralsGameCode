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

#include "GameClient/MenuStyle.h"

#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetCheckBox.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetSlider.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/IMEManager.h"
#include "GameClient/Image.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/MenuText.h"
#include "GameClient/Mouse.h"

#include <map>
#include <vector>

namespace MenuStyle
{


static Int roundToInt(Real value)
{
	return (Int)floorf(value + 0.5f);
}

Color fade(Color color, Real opacity)
{
	const UnsignedInt argb = (UnsignedInt)color;
	const UnsignedInt alpha = (UnsignedInt)roundToInt((Real)(argb >> 24) * clamp(0.0f, opacity, 1.0f));
	return (Color)((alpha << 24) | (argb & 0x00FFFFFF));
}

Bool isActive()
{
	return TheGlobalData != nullptr && !TheGlobalData->m_headless && TheDisplay != nullptr && TheFontLibrary != nullptr;
}

//-------------------------------------------------------------------------------------------------
// Texts. A display string keeps its built sentence as long as text and font stay the same, so each text on the screen has its
// own one here. Texts that were not drawn for a while (a running clock, a closed screen) go again.
//-------------------------------------------------------------------------------------------------
namespace
{
	struct TextKey
	{
		GameFont *font;
		Int wrap;
		Color color;	///< the same words in two colors (a list and its field) would build the sentence again for each drawing
		UnicodeString text;

		bool operator<(const TextKey &other) const
		{
			if (font != other.font)
				return font < other.font;
			if (wrap != other.wrap)
				return wrap < other.wrap;
			if (color != other.color)
				return color < other.color;
			return text.compare(other.text) < 0;
		}
	};

	struct TextEntry
	{
		DisplayString *string;
		UnsignedInt lastUse;
	};

	typedef std::map<TextKey, TextEntry> TextMap;
	TextMap s_strings;
	const size_t MAX_STRINGS = 300;
	const UnsignedInt STRING_KEEP_MS = 5000;

	void freeOldStrings(UnsignedInt now)
	{
		for (TextMap::iterator it = s_strings.begin(); it != s_strings.end();)
		{
			if (now - it->second.lastUse > STRING_KEEP_MS)
			{
				TheDisplayStringManager->freeDisplayString(it->second.string);
				s_strings.erase(it++);
			}
			else
				++it;
		}
	}

	DisplayString *getString(const UnicodeString &text, GameFont *font, Int wrap, Color color = 0)
	{
		const UnsignedInt now = timeGetTime();
		TextKey key;
		key.font = font;
		key.wrap = wrap;
		key.color = color;
		key.text = text;
		TextMap::iterator it = s_strings.find(key);
		if (it == s_strings.end())
		{
			if (s_strings.size() >= MAX_STRINGS)
				freeOldStrings(now);
			TextEntry entry;
			entry.string = TheDisplayStringManager->newDisplayString();
			entry.string->setFont(font);
			entry.string->setWordWrap(wrap);
			entry.string->setText(text);
			it = s_strings.insert(std::make_pair(key, entry)).first;
		}
		it->second.lastUse = now;
		return it->second.string;
	}

	GameFont *getFont(Int pixelSize, Weight weight)
	{
		static const char *const s_names[WEIGHT_COUNT] = { "Segoe UI Light", "Segoe UI", "Segoe UI Semibold" };
		const Int points = max(7, roundToInt((Real)pixelSize * 0.75f));	// the font library counts 96 dots per inch
		return TheFontLibrary->getFont(s_names[weight], points, FALSE);
	}

	Int getTextWidth(const UnicodeString &text, GameFont *font)
	{
		return text.isEmpty() ? 0 : getString(text, font, 0)->getWidth();
	}

	/// The text, shortened with three dots when it is wider than the place.
	UnicodeString fitText(const UnicodeString &text, GameFont *font, Int width)
	{
		if (getTextWidth(text, font) <= width)
			return text;
		DisplayString *string = getString(text, font, 0);
		const Int room = width - getTextWidth(UnicodeString(L"..."), font);
		Int length = text.getLength();
		while (length > 0 && string->getWidth(length) > room)
			--length;
		while (length > 0 && text.getCharAt(length - 1) == L' ')
			--length;
		UnicodeString shorter = text;
		shorter.truncateTo(length);
		shorter.concat(L"...");
		return shorter;
	}

	void drawString(DisplayString *string, Int x, Int y, Color color, const IRegion2D *clip)
	{
		IRegion2D region;
		if (clip != nullptr)
			region = *clip;
		else
		{
			region.lo.x = 0;
			region.lo.y = 0;
			region.hi.x = TheDisplay->getWidth();
			region.hi.y = TheDisplay->getHeight();
		}
		string->setClipRegion(&region);
		string->draw(x, y, color, 0);
	}

	/// One line in the middle of the height.
	Int drawLineOfText(const UnicodeString &text, GameFont *font, Int x, Int y, Int width, Int height, Color color, Align align)
	{
		if (font == nullptr || text.isEmpty() || width <= 0)
			return 0;
		const UnicodeString fitting = fitText(text, font, width);
		DisplayString *string = getString(fitting, font, 0, color);
		const Int textWidth = string->getWidth();
		if (align == CENTER)
			x += (width - textWidth) / 2;
		else if (align == RIGHT)
			x += width - textWidth;
		drawString(string, x, y + (height - font->height) / 2, color, nullptr);
		return textWidth;
	}
}

//-------------------------------------------------------------------------------------------------
// Signs. They are drawn once for each size in pixels, with soft edges, so they are sharp at every resolution.
//-------------------------------------------------------------------------------------------------
namespace
{
	struct IconKey
	{
		Int icon, width, height;

		bool operator<(const IconKey &other) const
		{
			if (icon != other.icon)
				return icon < other.icon;
			if (width != other.width)
				return width < other.width;
			return height < other.height;
		}
	};
	typedef std::map<IconKey, Image *> IconMap;
	IconMap s_icons;

	Real distanceToLine(Real x, Real y, Real x0, Real y0, Real x1, Real y1)
	{
		const Real dx = x1 - x0;
		const Real dy = y1 - y0;
		const Real part = clamp(0.0f, ((x - x0) * dx + (y - y0) * dy) / (dx * dx + dy * dy), 1.0f);
		const Real ox = x - (x0 + part * dx);
		const Real oy = y - (y0 + part * dy);
		return sqrtf(ox * ox + oy * oy);
	}

	/// The three points of a sign in a box of 1 x 1.
	void getIconPoints(Icon icon, Real points[6])
	{
		static const Real s_points[ICON_COUNT][6] =
		{
			{ 0.0f, 0.0f, 0.5f, 1.0f, 1.0f, 0.0f },
			{ 0.0f, 0.0f, 1.0f, 0.5f, 0.0f, 1.0f },
			{ 0.0f, 0.55f, 0.36f, 1.0f, 1.0f, 0.0f },
			{ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
			{ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
			{ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
			{ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
			{ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
			{ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
		};
		memcpy(points, s_points[icon], sizeof(s_points[icon]));
	}

	/// The heart in a box of 1 x 1. Its curve is x = 16 sin^3 t, y = 13 cos t - 5 cos 2t - 2 cos 3t - cos 4t.
	Bool isInHeart(Real x, Real y)
	{
		const Real TOP = 11.93f;
		const Real HEIGHT = 28.93f;
		const Real side = fabsf(2.0f * x - 1.0f);	// 0 in the middle, 1 at the edge
		if (side >= 1.0f)
			return FALSE;
		const Real up = TOP - y * HEIGHT;
		const Real angle = asinf(cbrtf(side));
		const Real angles[] = { angle, PI - angle };	// the upper and the lower edge above this place
		Real edges[2];
		for (Int i = 0; i < 2; ++i)
		{
			const Real t = angles[i];
			edges[i] = 13.0f * cosf(t) - 5.0f * cosf(2.0f * t) - 2.0f * cosf(3.0f * t) - cosf(4.0f * t);
		}
		return up <= edges[0] && up >= edges[1];
	}

	/// The darkness of the main menu from left to right: dense behind the list, nothing where the scene shows.
	Real getShadeOpacity(Real x)
	{
		static const Real s_stops[][2] = { { 0.0f, 0.93f }, { 480.0f, 0.86f }, { 820.0f, 0.5f }, { 1150.0f, 0.0f } };
		for (Int i = 1; i < (Int)ARRAY_SIZE(s_stops); ++i)
		{
			if (x <= s_stops[i][0])
			{
				const Real part = (x - s_stops[i - 1][0]) / (s_stops[i][0] - s_stops[i - 1][0]);
				return s_stops[i - 1][1] + part * (s_stops[i][1] - s_stops[i - 1][1]);
			}
		}
		return 0.0f;
	}

	const Image *getIcon(Icon icon, Int width, Int height, Real stroke)
	{
		IconKey key;
		key.icon = icon;
		key.width = width;
		key.height = height;
		const IconMap::const_iterator found = s_icons.find(key);
		if (found != s_icons.end())
			return found->second;

		std::vector<UnsignedByte> opacity(width * height);
		if (icon == ICON_SHADE || icon == ICON_FADE)
		{
			for (Int x = 0; x < width; ++x)
			{
				const Real part = ((Real)x + 0.5f) / (Real)width;
				opacity[x] = (UnsignedByte)roundToInt(255.0f * (icon == ICON_FADE ? 1.0f - part : getShadeOpacity(part * 1150.0f)));
			}
			for (Int y = 1; y < height; ++y)
				memcpy(&opacity[y * width], &opacity[0], width);
		}
		else if (icon == ICON_GLOW)
		{
			for (Int y = 0; y < height; ++y)
			{
				for (Int x = 0; x < width; ++x)
				{
					const Real dx = ((Real)x + 0.5f) / (Real)width * 2.0f - 1.0f;
					const Real dy = ((Real)y + 0.5f) / (Real)height * 2.0f - 1.0f;
					const Real part = max(0.0f, 1.0f - sqrtf(dx * dx + dy * dy));
					opacity[y * width + x] = (UnsignedByte)roundToInt(255.0f * part * part * (3.0f - 2.0f * part));
				}
			}
		}
		else if (icon == ICON_HEART)
		{
			const Int PARTS = 8;	// of a pixel in each direction, for a soft edge
			for (Int y = 0; y < height; ++y)
			{
				for (Int x = 0; x < width; ++x)
				{
					Int inside = 0;
					for (Int i = 0; i < PARTS * PARTS; ++i)
					{
						if (isInHeart(((Real)x + ((Real)(i % PARTS) + 0.5f) / PARTS) / (Real)width, ((Real)y + ((Real)(i / PARTS) + 0.5f) / PARTS) / (Real)height))
							++inside;
					}
					opacity[y * width + x] = (UnsignedByte)(inside * 255 / (PARTS * PARTS));
				}
			}
		}
		else if (icon == ICON_DISC || icon == ICON_RING)
		{
			const Real radius = (Real)min(width, height) * 0.5f;
			for (Int y = 0; y < height; ++y)
			{
				for (Int x = 0; x < width; ++x)
				{
					const Real dx = (Real)x + 0.5f - (Real)width * 0.5f;
					const Real dy = (Real)y + 0.5f - (Real)height * 0.5f;
					const Real distance = sqrtf(dx * dx + dy * dy);
					Real part = clamp(0.0f, radius - distance + 0.5f, 1.0f);
					if (icon == ICON_RING)
						part = min(part, clamp(0.0f, distance - (radius - stroke) + 0.5f, 1.0f));
					opacity[y * width + x] = (UnsignedByte)roundToInt(255.0f * part);
				}
			}
		}
		else
		{
			Real p[6];
			getIconPoints(icon, p);
			const Real half = stroke * 0.5f;
			for (Int i = 0; i < 3; ++i)
			{
				p[i * 2] = half + p[i * 2] * ((Real)width - stroke);
				p[i * 2 + 1] = half + p[i * 2 + 1] * ((Real)height - stroke);
			}
			for (Int y = 0; y < height; ++y)
			{
				for (Int x = 0; x < width; ++x)
				{
					const Real cx = (Real)x + 0.5f;
					const Real cy = (Real)y + 0.5f;
					const Real distance = min(distanceToLine(cx, cy, p[0], p[1], p[2], p[3]), distanceToLine(cx, cy, p[2], p[3], p[4], p[5]));
					opacity[y * width + x] = (UnsignedByte)roundToInt(255.0f * clamp(0.0f, half - distance + 0.5f, 1.0f));
				}
			}
		}
		Image *image = TheDisplay->createMaskImage(width, height, &opacity[0]);
		s_icons[key] = image;
		return image;
	}

	const char *const s_pictureNames[PICTURE_COUNT] =
	{
		"PICTURE_VICTORY", "PICTURE_DEFEAT",
		"PICTURE_UNITS_BUILT", "PICTURE_UNITS_LOST", "PICTURE_UNITS_DESTROYED",
		"PICTURE_BUILDINGS_BUILT", "PICTURE_BUILDINGS_LOST", "PICTURE_BUILDINGS_DESTROYED", "PICTURE_RESOURCES",
		"PICTURE_LOGO",
	};

	/// The picture reduced to the size it is drawn with: each pixel is the mean of the area below it.
	void resizePicture(const std::vector<UnsignedInt> &source, Int sourceWidth, Int sourceHeight, std::vector<UnsignedInt> &target, Int width, Int height)
	{
		target.resize(width * height);
		const Real stepX = (Real)sourceWidth / (Real)width;
		const Real stepY = (Real)sourceHeight / (Real)height;
		for (Int y = 0; y < height; ++y)
		{
			const Real top = (Real)y * stepY;
			const Real bottom = max(top + 1.0f, top + stepY);
			for (Int x = 0; x < width; ++x)
			{
				const Real left = (Real)x * stepX;
				const Real right = max(left + 1.0f, left + stepX);
				Real area = 0.0f;
				Real sum[4] = { 0.0f, 0.0f, 0.0f, 0.0f };	// blue, green, red (each times the opacity), opacity
				for (Int sy = (Int)top; sy < sourceHeight && (Real)sy < bottom; ++sy)
				{
					const Real partY = min(bottom, (Real)(sy + 1)) - max(top, (Real)sy);
					for (Int sx = (Int)left; sx < sourceWidth && (Real)sx < right; ++sx)
					{
						const Real part = partY * (min(right, (Real)(sx + 1)) - max(left, (Real)sx));
						const UnsignedInt pixel = source[sy * sourceWidth + sx];
						const Real alpha = part * (Real)(pixel >> 24);
						for (Int i = 0; i < 3; ++i)
							sum[i] += alpha * (Real)((pixel >> (i * 8)) & 0xFF);
						sum[3] += alpha;
						area += part;
					}
				}
				UnsignedInt result = 0;
				if (sum[3] > 0.0f)
				{
					for (Int i = 0; i < 3; ++i)
						result |= (UnsignedInt)clamp(0, roundToInt(sum[i] / sum[3]), 255) << (i * 8);
					result |= (UnsignedInt)clamp(0, roundToInt(sum[3] / area), 255) << 24;
				}
				target[y * width + x] = result;
			}
		}
	}

	/// width and height: the box in pixels, on return the size of the picture in it.
	const Image *getPicture(Picture picture, Int &width, Int &height)
	{
		IconKey key;
		key.icon = ICON_COUNT + picture;
		key.width = width;
		key.height = height;
		IconMap::const_iterator found = s_icons.find(key);
		if (found == s_icons.end())
		{
			Image *image = nullptr;
			std::vector<UnsignedInt> source;
			Int sourceWidth = 0;
			Int sourceHeight = 0;
			if (TheDisplay->readPicture(s_pictureNames[picture], sourceWidth, sourceHeight, source))
			{
				const Real scale = min((Real)width / (Real)sourceWidth, (Real)height / (Real)sourceHeight);
				const Int fittingWidth = max(1, roundToInt((Real)sourceWidth * scale));
				const Int fittingHeight = max(1, roundToInt((Real)sourceHeight * scale));
				std::vector<UnsignedInt> fitting;
				resizePicture(source, sourceWidth, sourceHeight, fitting, fittingWidth, fittingHeight);
				image = TheDisplay->createColorImage(fittingWidth, fittingHeight, &fitting[0]);
			}
			found = s_icons.insert(std::make_pair(key, image)).first;
		}
		if (found->second != nullptr)
		{
			width = found->second->getImageWidth();
			height = found->second->getImageHeight();
		}
		return found->second;
	}
}

//-------------------------------------------------------------------------------------------------
// Page
//-------------------------------------------------------------------------------------------------
Page::Page(Real maxWidth, Real minWidth)
{
	const Real screenWidth = (Real)TheDisplay->getWidth();
	const Real screenHeight = (Real)TheDisplay->getHeight();
	m_scale = min(screenWidth / minWidth, screenHeight / PAGE_HEIGHT);
	m_width = screenWidth / m_scale;
	m_height = screenHeight / m_scale;
	m_left = 0.0f;
	if (maxWidth > 0.0f && m_width > maxWidth)
	{
		m_left = (Real)roundToInt((m_width - maxWidth) * m_scale * 0.5f);
		m_width = maxWidth;
	}
}

Int Page::pixelX(Real x) const
{
	return roundToInt(m_left + x * m_scale);
}

Int Page::pixelY(Real y) const
{
	return roundToInt(y * m_scale);
}

Int Page::pixels(Real length) const
{
	return max(1, roundToInt(length * m_scale));
}

void Page::place(GameWindow *window, Real x, Real y, Real width, Real height) const
{
	if (window == nullptr)
		return;
	Int parentX = 0;
	Int parentY = 0;
	if (window->winGetParent() != nullptr)
		window->winGetParent()->winGetScreenPosition(&parentX, &parentY);
	const Int left = pixelX(x);
	const Int top = pixelY(y);
	window->winSetPosition(left - parentX, top - parentY);
	window->winSetSize(max(1, pixelX(x + width) - left), max(1, pixelY(y + height) - top));
}

void Page::getPlace(GameWindow *window, Real &x, Real &y, Real &width, Real &height) const
{
	Int left = 0, top = 0, w = 0, h = 0;
	window->winGetScreenPosition(&left, &top);
	window->winGetSize(&w, &h);
	if (BitIsSet(window->winGetStyle(), GWS_COMBO_BOX))
	{
		const ComboBoxData *combo = (const ComboBoxData *)window->winGetUserData();
		Int unused = 0;
		if (combo->listBox != nullptr && !combo->listBox->winIsHidden())
			combo->editBox->winGetSize(&unused, &h);	// the window is higher while the list is open
	}
	x = ((Real)left - m_left) / m_scale;
	y = (Real)top / m_scale;
	width = (Real)w / m_scale;
	height = (Real)h / m_scale;
}

void Page::placeFullScreen(GameWindow *window)
{
	if (window == nullptr)
		return;
	Int parentX = 0;
	Int parentY = 0;
	if (window->winGetParent() != nullptr)
		window->winGetParent()->winGetScreenPosition(&parentX, &parentY);
	window->winSetPosition(-parentX, -parentY);
	window->winSetSize(TheDisplay->getWidth(), TheDisplay->getHeight());
}

void Page::fill(Real x, Real y, Real width, Real height, Color color) const
{
	const Int left = pixelX(x);
	const Int top = pixelY(y);
	TheDisplay->drawFillRect(left, top, max(1, pixelX(x + width) - left), max(1, pixelY(y + height) - top), color);
}

void Page::line(Real x, Real y, Real width, Color color) const
{
	const Int left = pixelX(x);
	TheDisplay->drawFillRect(left, pixelY(y), pixelX(x + width) - left, max(1, (Int)m_scale), color);
}

void Page::glass(Real x, Real y, Real width, Real height, Real opacity) const
{
	fill(x, y, width, height, fade(GLASS, opacity));
}

void Page::frame(Real x, Real y, Real width, Real height, Real thickness, Color color) const
{
	const Int left = pixelX(x);
	const Int top = pixelY(y);
	const Int w = pixelX(x + width) - left;
	const Int h = pixelY(y + height) - top;
	const Int t = pixels(thickness);
	TheDisplay->drawFillRect(left, top, w, t, color);
	TheDisplay->drawFillRect(left, top + h - t, w, t, color);
	TheDisplay->drawFillRect(left, top + t, t, h - 2 * t, color);
	TheDisplay->drawFillRect(left + w - t, top + t, t, h - 2 * t, color);
}

void Page::icon(Icon icon, Real x, Real y, Real width, Real height, Color color) const
{
	const Int w = max(3, pixels(width));
	const Int h = max(3, pixels(height));
	const Image *image = getIcon(icon, w, h, max(1.2f, 3.0f * m_scale));
	const Int left = pixelX(x);
	const Int top = pixelY(y);
	TheDisplay->drawImage(image, left, top, left + w, top + h, color);
}

void Page::picture(Picture picture, Real x, Real y, Real width, Real height, Real opacity) const
{
	const Int boxWidth = pixels(width);
	const Int boxHeight = pixels(height);
	Int w = boxWidth;
	Int h = boxHeight;
	const Image *image = getPicture(picture, w, h);
	if (image == nullptr)
		return;
	const Int left = pixelX(x) + (boxWidth - w) / 2;
	const Int top = pixelY(y) + (boxHeight - h) / 2;
	TheDisplay->drawImage(image, left, top, left + w, top + h, fade(WHITE, opacity));
}

void Page::glow(Real centerX, Real centerY, Real width, Real height, Color color) const
{
	TheDisplay->drawImage(getIcon(ICON_GLOW, 256, 256, 0.0f), pixelX(centerX - width * 0.5f), pixelY(centerY - height * 0.5f),
		pixelX(centerX + width * 0.5f), pixelY(centerY + height * 0.5f), color);
}

void Page::glowLine(Real x, Real y, Real width, Real height, Real opacity) const
{
	TheDisplay->drawImage(getIcon(ICON_FADE, 256, 2, 0.0f), pixelX(x), pixelY(y), pixelX(x + width), pixelY(y + height), fade(ACCENT, 0.4f * opacity));
	fill(x, y, 6.0f, height, fade(ACCENT, opacity));
}

void Page::image(const Image *image, Real x, Real y, Real width, Real height, Bool centered) const
{
	if (image == nullptr || image->getImageWidth() <= 0 || image->getImageHeight() <= 0)
		return;
	const Real scale = min(width / (Real)image->getImageWidth(), height / (Real)image->getImageHeight());
	const Real w = scale * (Real)image->getImageWidth();
	const Real h = scale * (Real)image->getImageHeight();
	if (centered)
	{
		x += (width - w) * 0.5f;
		y += (height - h) * 0.5f;
	}
	TheDisplay->drawImage(image, pixelX(x), pixelY(y), pixelX(x + w), pixelY(y + h));
}

Real Page::text(const UnicodeString &text, Real x, Real y, Real width, Real height, Real size, Weight weight, Color color, Align align) const
{
	const Int left = pixelX(x);
	const Int top = pixelY(y);
	return (Real)drawLineOfText(text, getFont(roundToInt(size * m_scale), weight), left, top, pixelX(x + width) - left,
		pixelY(y + height) - top, color, align) / m_scale;
}

Real Page::paragraph(const UnicodeString &text, Real x, Real y, Real width, Real size, Weight weight, Color color) const
{
	GameFont *font = getFont(roundToInt(size * m_scale), weight);
	if (font == nullptr || text.isEmpty())
		return 0.0f;
	DisplayString *string = getString(text, font, pixels(width), color);
	Int textWidth = 0;
	Int textHeight = 0;
	string->getSize(&textWidth, &textHeight);
	drawString(string, pixelX(x), pixelY(y), color, nullptr);
	return (Real)textHeight / m_scale;
}

Real Page::paragraphHeight(const UnicodeString &text, Real width, Real size, Weight weight) const
{
	GameFont *font = getFont(roundToInt(size * m_scale), weight);
	if (font == nullptr || text.isEmpty())
		return 0.0f;
	Int textWidth = 0;
	Int textHeight = 0;
	getString(text, font, pixels(width))->getSize(&textWidth, &textHeight);
	return (Real)textHeight / m_scale;
}

Real Page::textWidth(const UnicodeString &text, Real size, Weight weight) const
{
	GameFont *font = getFont(roundToInt(size * m_scale), weight);
	return font != nullptr ? (Real)getTextWidth(text, font) / m_scale : 0.0f;
}

FittedName Page::fitName(const UnicodeString &name, Real width, Real lineHeight, Real room, Real size, Real smallestLine, Real smallest, Weight weight) const
{
	FittedName fitted;
	fitted.isWhole = TRUE;
	for (Int i = 0; i < name.getLength(); ++i)	// some names have line breaks for a narrow place of the old panel
		fitted.text.concat(name.getCharAt(i) == L'\n' ? L' ' : name.getCharAt(i));
	fitted.text.trim();

	fitted.isOneLine = TRUE;
	fitted.height = lineHeight;
	for (fitted.size = size; fitted.size >= smallestLine; fitted.size -= 1.0f)
	{
		if (textWidth(fitted.text, fitted.size, weight) <= width)
			return fitted;
	}

	// a word alone may be wider than the place: letters that small are found here too
	Real widest = 0.0f;
	UnicodeString word;
	for (Int i = 0; i <= fitted.text.getLength(); ++i)
	{
		if (i < fitted.text.getLength() && fitted.text.getCharAt(i) != L' ')
		{
			word.concat(fitted.text.getCharAt(i));
			continue;
		}
		widest = max(widest, textWidth(word, smallest, weight) / smallest);
		word.clear();
	}
	fitted.isOneLine = FALSE;
	for (fitted.size = max(smallest, size - 1.0f); ; fitted.size -= 1.0f)
	{
		fitted.height = paragraphHeight(fitted.text, width, fitted.size, weight);
		if (fitted.height <= room && widest * fitted.size <= width)
			return fitted;
		if (fitted.size - 1.0f < smallest)
			break;
	}

	// not even so: word after word goes
	fitted.isWhole = FALSE;
	const UnicodeString whole = fitted.text;
	for (Int length = whole.getLength() - 1; length > 0; --length)
	{
		if (whole.getCharAt(length) != L' ')
			continue;
		UnicodeString shorter = whole;
		shorter.truncateTo(length);
		while (!shorter.isEmpty() && wcschr(L" -,.:;(", shorter.getCharAt(shorter.getLength() - 1)) != nullptr)
			shorter.truncateTo(shorter.getLength() - 1);
		if (shorter.isEmpty())
			break;
		shorter.concat(L"...");
		fitted.height = paragraphHeight(shorter, width, fitted.size, weight);
		if (fitted.height <= room && widest * fitted.size <= width)
		{
			fitted.text = shorter;
			return fitted;
		}
	}
	// a single word that is too wide, or room for one line only: text() cuts it at a letter
	fitted.isOneLine = TRUE;
	fitted.size = smallestLine;
	fitted.height = lineHeight;
	return fitted;
}

void Page::drawName(const FittedName &name, Real x, Real y, Real width, Weight weight, Color color) const
{
	if (name.isOneLine)
		text(name.text, x, y, width, name.height, name.size, weight, color);
	else
		paragraph(name.text, x, y, width, name.size, weight, color);
}

void Page::shade(Real opacity) const
{
	TheDisplay->drawFillRect(0, 0, TheDisplay->getWidth(), TheDisplay->getHeight(), fade(SHADE, opacity));
}

void Page::shadeLeft() const
{
	TheDisplay->drawImage(getIcon(ICON_SHADE, 256, 2, 0.0f), 0, 0, pixels(1150.0f), TheDisplay->getHeight(), SHADE);
}

//-------------------------------------------------------------------------------------------------
// Looks. The table keeps the look of each window; a window of an old screen never asks it, because only dress() gives a window
// the drawing functions below. A new window at the address of an old one gets its look from dress() again.
//-------------------------------------------------------------------------------------------------
namespace
{
	typedef std::map<GameWindow *, Look> LookMap;
	LookMap s_looks;

	/// The control in units of the page, measured from the screen, so the drawing below needs no place of its own.
	struct Box
	{
		Real x, y, width, height;
	};

	Box getBox(GameWindow *window, const Page &page)
	{
		Int x = 0, y = 0, width = 0, height = 0;
		window->winGetScreenPosition(&x, &y);
		window->winGetSize(&width, &height);
		const Real scale = (Real)TheDisplay->getHeight() / page.height();
		Box box;
		box.x = (Real)x / scale;
		box.y = (Real)y / scale;
		box.width = (Real)width / scale;
		box.height = (Real)height / scale;
		return box;
	}

	Bool isHot(GameWindow *window)
	{
		return BitIsSet(window->winGetStatus(), WIN_STATUS_ENABLED) && BitIsSet(window->winGetInstanceData()->getState(), WIN_STATE_HILITED);
	}

	/// 0 to 1: how far the light under the mouse has come, all of it after a tenth of a second.
	Real getHover(Look &look, Bool hot)
	{
		const UnsignedInt now = timeGetTime();
		const UnsignedInt passed = now - look.hoverTime;
		look.hoverTime = now;
		if (passed > 500)
			look.hover = 0.0f;	// not drawn for a while: it starts anew
		const Real step = (Real)min(passed, (UnsignedInt)50) / 100.0f;
		look.hover = clamp(0.0f, look.hover + (hot ? step : -step), 1.0f);
		return look.hover * (2.0f - look.hover);
	}

	/// So far the text goes to the right under the mouse, less when it would be cut off then.
	Real getHoverShift(Real room, Real textWidth)
	{
		return clamp(0.0f, room - textWidth - 1.0f, 16.0f);
	}

	/// Under the mouse a button gets lighter, with a yellow edge below.
	void drawHotField(const Page &page, const Box &b, Real hover)
	{
		if (hover <= 0.0f)
			return;
		page.fill(b.x, b.y, b.width, b.height, fade((Color)0x1AFFFFFF, hover));
		page.fill(b.x, b.y, b.width, b.height, fade(ACCENT, 0.16f * hover));
		page.fill(b.x, b.y + b.height - 4.0f, b.width, 4.0f, fade(ACCENT, hover));
	}

	Bool isMouseOver(Int x, Int y, Int width, Int height)
	{
		if (TheMouse == nullptr || !TheMouse->getVisibility())
			return FALSE;
		const ICoord2D &pos = TheMouse->getMouseStatus()->pos;
		return pos.x >= x && pos.x < x + width && pos.y >= y && pos.y < y + height;
	}

	/// The mouse is over the window or one of its parts, and no other window lies between.
	Bool hasMouse(GameWindow *window)
	{
		if (TheMouse == nullptr || !TheMouse->getVisibility())
			return FALSE;
		const ICoord2D &pos = TheMouse->getMouseStatus()->pos;
		GameWindow *under = TheWindowManager->getWindowUnderCursor(pos.x, pos.y);
		if (under != nullptr)
			return under == window || window->winIsChild(under);
		// none is said of a part without input, the text of a combo box is one
		Int x = 0, y = 0, width = 0, height = 0;
		window->winGetScreenPosition(&x, &y);
		window->winGetSize(&width, &height);
		return isMouseOver(x, y, width, height);
	}

	UnicodeString getTitle(GameWindow *window, const Look &look)
	{
		return look.title.isEmpty() ? window->winGetText() : look.title;
	}

	Real getSize(const Look &look, Real usual)
	{
		return look.size > 0.0f ? look.size : usual;
	}

	/// A control that cannot be used now is drawn faint.
	Real getOpacity(GameWindow *window)
	{
		return BitIsSet(window->winGetStatus(), WIN_STATUS_ENABLED) ? 1.0f : 0.4f;
	}

	// HEART_BUTTON
	const Real HEART_PADDING = 28.0f;
	const Real HEART_WIDTH = 24.0f;
	const Real HEART_HEIGHT = 22.0f;
	const Real HEART_GAP = 15.0f;
	const Real HEART_TEXT = 23.0f;

	void drawButton(GameWindow *window, WinInstanceData *)
	{
		const LookMap::iterator found = s_looks.find(window);
		if (found == s_looks.end())
			return;
		Look &look = found->second;
		const Page page;
		const Box b = getBox(window, page);
		const Real opacity = getOpacity(window);
		const Bool hot = isHot(window);
		const Real hover = getHover(look, hot);
		const UnicodeString title = getTitle(window, look);

		switch (look.kind)
		{
			case PAGE:
				break;	// only its own picture

			case MENU_ITEM:
			{
				if (hover > 0.0f)
					page.glowLine(b.x - 28.0f, b.y, b.width + 28.0f, b.height, hover);
				if (look.selected)
					page.fill(b.x - 28.0f, b.y + (b.height - 38.0f) * 0.5f, 5.0f, 38.0f, ACCENT);
				const Real size = getSize(look, 34.0f);
				const Real room = b.width - 30.0f;
				const Weight weight = look.selected ? SEMIBOLD : hot && page.textWidth(title, size, REGULAR) < room ? REGULAR : LIGHT;
				const Real shift = look.selected || hover <= 0.0f ? 0.0f : hover * getHoverShift(room, page.textWidth(title, size, weight));
				page.text(title, b.x + shift, b.y, room - shift, b.height, size, weight, fade(look.selected || hot ? WHITE : TEXT, opacity));
				if (look.arrow && (look.selected || hot))
					page.icon(ICON_CHEVRON_RIGHT, b.x + b.width - 14.0f, b.y + (b.height - 24.0f) * 0.5f, 14.0f, 24.0f, ACCENT);
				break;
			}

			case SIDE_ITEM:
			{
				if (look.selected)
				{
					page.fill(b.x, b.y, b.width, b.height, 0x1AFFFFFF);
					page.fill(b.x, b.y, 5.0f, b.height, ACCENT);
				}
				const Real titleHeight = 36.0f;
				const Real hintHeight = look.hint.isEmpty() ? 0.0f : 27.0f;
				// the letters stand lower in their lines than the lines in the row
				const Real top = b.y + (b.height - titleHeight - hintHeight) * 0.5f - (look.hint.isEmpty() ? 2.0f : 5.0f);
				if (look.quiet)
					page.line(b.x + 33.0f, b.y, b.width - 66.0f, LINE);
				if (hover > 0.0f)
					page.glowLine(b.x, b.y, b.width, b.height, hover);
				const Real left = b.x + 33.0f + 16.0f * hover;	// the room right of the text is wider than this
				page.text(title, left, top, b.width - 60.0f, titleHeight, getSize(look, 27.0f), look.quiet && !hot ? REGULAR : SEMIBOLD,
					fade(look.quiet && !hot ? TEXT_SOFT : WHITE, opacity));
				if (!look.hint.isEmpty())
					page.text(look.hint, left, top + titleHeight, b.width - 60.0f, hintHeight, 20.0f, REGULAR, fade(hot ? TEXT : TEXT_SOFT, opacity));
				break;
			}

			case PRIMARY:
				page.fill(b.x, b.y, b.width, b.height, fade(hot ? ACCENT_HOVER : ACCENT, opacity));
				if (look.hint.isEmpty())
					page.text(title, b.x + 12.0f, b.y, b.width - 24.0f, b.height, getSize(look, 26.0f), SEMIBOLD, ACCENT_TEXT, CENTER);
				else
				{
					const Real right = page.textWidth(look.hint, 22.0f, SEMIBOLD);
					page.text(title, b.x + 24.0f, b.y, b.width - 72.0f - right, b.height, getSize(look, 29.0f), SEMIBOLD, ACCENT_TEXT);
					page.text(look.hint, b.x + b.width - 24.0f - right, b.y, right + 2.0f, b.height, 22.0f, SEMIBOLD, (Color)0xFF3D2A05);
				}
				break;

			case BUTTON:
				page.fill(b.x, b.y, b.width, b.height, fade(FIELD, opacity));
				drawHotField(page, b, hover);
				page.text(title, b.x + 12.0f, b.y, b.width - 24.0f, b.height, getSize(look, 26.0f), look.weight, fade(WHITE, opacity), CENTER);
				break;

			case HEART_BUTTON:
			{
				page.fill(b.x, b.y, b.width, b.height, fade(SHADE, 0.75f * opacity));
				page.frame(b.x, b.y, b.width, b.height, 1.0f, fade((Color)0x2EFFFFFF, opacity));
				if (hover > 0.0f)
					page.fill(b.x, b.y, b.width, b.height, fade(ACCENT, hover * opacity));
				page.icon(ICON_HEART, b.x + HEART_PADDING, b.y + (b.height - HEART_HEIGHT) * 0.5f, HEART_WIDTH, HEART_HEIGHT, fade(hot ? ACCENT_TEXT : ACCENT, opacity));
				const Real left = HEART_PADDING + HEART_WIDTH + HEART_GAP;
				page.text(title, b.x + left, b.y, b.width - left - 4.0f, b.height, getSize(look, HEART_TEXT), look.weight, fade(hot ? ACCENT_TEXT : TEXT, opacity));
				break;
			}

			case LINK:
			{
				const Real size = getSize(look, 26.0f);
				const Real width = page.text(title, b.x, b.y, b.width, b.height, size, look.weight, fade(hot ? WHITE : (Color)0xFFC4D0DB, opacity), look.align);
				if (hover > 0.0f && !title.isEmpty())
				{
					const Real left = look.align == RIGHT ? b.x + b.width - width : look.align == CENTER ? b.x + (b.width - width) * 0.5f : b.x;
					page.fill(left, b.y + b.height * 0.5f + size * 0.72f, width, 3.0f, fade(ACCENT, hover));
				}
				break;
			}

			case SEGMENT:
			{
				const Bool selected = look.selected || (BitIsSet(window->winGetStyle(), GWS_RADIO_BUTTON)
					&& BitIsSet(window->winGetInstanceData()->getState(), WIN_STATE_SELECTED));
				page.fill(b.x, b.y, b.width, b.height, selected ? WHITE : (Color)0x14FFFFFF);
				if (!selected)
					drawHotField(page, b, hover);
				page.text(title, b.x + 4.0f, b.y, b.width - 8.0f, b.height, getSize(look, 21.0f), selected ? SEMIBOLD : REGULAR,
					selected ? (Color)0xFF0B1520 : hot ? WHITE : (Color)0xFFB9C6D4, CENTER);
				break;
			}

			default:
				break;
		}
		if (look.paint != nullptr)
			look.paint(window, page);
	}

	void drawSwitch(GameWindow *window, WinInstanceData *)
	{
		const LookMap::const_iterator found = s_looks.find(window);
		if (found == s_looks.end())
			return;
		const Look &look = found->second;
		const Page page;
		const Box b = getBox(window, page);
		const Real opacity = getOpacity(window);
		const Bool on = GadgetCheckBoxIsChecked(window);
		const Bool isSmall = look.kind == SWITCH_SMALL;
		const Real width = isSmall ? 60.0f : 74.0f;
		const Real height = isSmall ? 30.0f : 38.0f;
		const Real knob = isSmall ? 22.0f : 28.0f;
		const Real gap = (height - knob) * 0.5f;
		const Real left = b.x + b.width - width;
		const Real top = b.y + (b.height - height) * 0.5f;
		const Bool hot = isHot(window);

		Real textRight = left - 24.0f;
		if (!isSmall && !look.quiet)
		{
			page.text(UnicodeString(MenuText::get(on ? MenuText::ON : MenuText::OFF)), left - 98.0f, b.y, 80.0f, b.height, 22.0f, REGULAR,
				fade(on ? WHITE : TEXT_DIM, opacity), RIGHT);
			textRight = left - 110.0f;
		}
		const UnicodeString title = getTitle(window, look);
		const Real size = getSize(look, isSmall ? 23.0f : 27.0f);
		const Color titleColor = fade(hot || !(isSmall || look.quiet) ? WHITE : look.quiet ? TEXT_SOFT : (Color)0xFFE4EBF1, opacity);
		if (look.hint.isEmpty())
			page.text(title, b.x, b.y, textRight - b.x, b.height, size, REGULAR, titleColor);
		else
		{
			const Real lines = 36.0f + 26.0f;
			const Real y = b.y + (b.height - lines) * 0.5f;
			page.text(title, b.x, y, textRight - b.x, 36.0f, size, REGULAR, titleColor);
			page.text(look.hint, b.x, y + 36.0f, textRight - b.x, 26.0f, 20.0f, REGULAR, fade(TEXT_DIM, opacity));
		}

		page.fill(left, top, width, height, fade(on ? (hot ? ACCENT_HOVER : ACCENT) : hot ? (Color)0x4DFFFFFF : (Color)0x33FFFFFF, opacity));
		page.fill(on ? left + width - gap - knob : left + gap, top + gap, knob, knob, fade(on ? WHITE : (Color)0xFFC4D0DB, opacity));
		if (look.paint != nullptr)
			look.paint(window, page);
	}

	const Real SLIDER_KNOB = 14.0f;

	/// The value stands right of the bar, inside the window.
	Real getSliderValueWidth(const Look &look)
	{
		return look.kind == SLIDER_SMALL ? 74.0f : 96.0f;
	}

	void drawSlider(GameWindow *window, WinInstanceData *)
	{
		const LookMap::const_iterator found = s_looks.find(window);
		if (found == s_looks.end())
			return;
		const Look &look = found->second;
		const Page page;
		const Box b = getBox(window, page);
		const Real opacity = getOpacity(window);
		const SliderData *slider = (const SliderData *)window->winGetUserData();
		const Real valueWidth = getSliderValueWidth(look);
		const Real width = b.width - valueWidth;
		const Int range = max(1, slider->maxVal - slider->minVal);
		const Real part = clamp(0.0f, (Real)(slider->position - slider->minVal) / (Real)range, 1.0f);
		const Real middle = b.y + b.height * 0.5f;
		const Real knobX = b.x + part * (width - SLIDER_KNOB);

		page.fill(b.x, middle - 3.0f, width, 6.0f, fade((Color)0x38FFFFFF, opacity));
		page.fill(b.x, middle - 3.0f, knobX - b.x + SLIDER_KNOB * 0.5f, 6.0f, fade(ACCENT, opacity));
		page.fill(knobX, middle - 15.0f, SLIDER_KNOB, 30.0f, fade(WHITE, opacity));

		UnicodeString value;
		if (look.value != nullptr)
			value = look.value(slider->position);
		else
			value.format(L"%d %%", roundToInt(part * 100.0f));
		page.text(value, b.x + width, b.y, valueWidth, b.height, look.kind == SLIDER_SMALL ? 22.0f : 25.0f, REGULAR, fade(WHITE, opacity), RIGHT);
	}

	void setSliderPosition(GameWindow *window, Int position)
	{
		const SliderData *slider = (const SliderData *)window->winGetUserData();
		position = clamp(slider->minVal, position, slider->maxVal);
		if (position == slider->position)
			return;
		TheWindowManager->winSendSystemMsg(window, GSM_SET_SLIDER, position, 0);
		TheWindowManager->winSendSystemMsg(window->winGetOwner(), GSM_SLIDER_TRACK, (WindowMsgData)window, position);
	}

	/// The knob goes to the place of the mouse, with a click anywhere on the bar as well as while it is dragged.
	WindowMsgHandledType sliderInput(GameWindow *window, UnsignedInt msg, WindowMsgData data1, WindowMsgData data2)
	{
		const SliderData *slider = (const SliderData *)window->winGetUserData();
		switch (msg)
		{
			case GWM_LEFT_DOWN:
			case GWM_LEFT_DRAG:
			case GWM_LEFT_UP:
			{
				const LookMap::const_iterator found = s_looks.find(window);
				if (found == s_looks.end())
					return MSG_IGNORED;
				const Page page;
				Int x = 0, y = 0, width = 0, height = 0;
				window->winGetScreenPosition(&x, &y);
				window->winGetSize(&width, &height);
				const Int knob = page.pixels(SLIDER_KNOB);
				const Int room = width - page.pixels(getSliderValueWidth(found->second)) - knob;
				const Real part = clamp(0.0f, (Real)((Int)(data1 & 0xFFFF) - x - knob / 2) / (Real)max(1, room), 1.0f);
				setSliderPosition(window, slider->minVal + roundToInt(part * (Real)(slider->maxVal - slider->minVal)));
				return MSG_HANDLED;
			}

			case GWM_CHAR:
				if (data1 == KEY_LEFT || data1 == KEY_RIGHT)
				{
					if (BitIsSet(data2, KEY_STATE_DOWN))
						setSliderPosition(window, slider->position + (data1 == KEY_RIGHT ? 1 : -1) * max(1, (slider->maxVal - slider->minVal) / 50));
					return MSG_HANDLED;
				}
				break;

			default:
				break;
		}
		return GadgetHorizontalSliderInput(window, msg, data1, data2);
	}

	void drawProgress(GameWindow *window, WinInstanceData *)
	{
		const Page page;
		const Box b = getBox(window, page);
		const Real part = clamp(0.0f, (Real)(Int)(intptr_t)window->winGetUserData() / 100.0f, 1.0f);
		page.fill(b.x, b.y, b.width, b.height, (Color)0x38FFFFFF);
		page.fill(b.x, b.y, b.width * part, b.height, ACCENT);
	}

	/// FALSE while all lines of the list fit: then its scroll bar is not drawn.
	Bool isScrollBarNeeded(GameWindow *slider)
	{
		GameWindow *listWindow = slider != nullptr ? slider->winGetParent() : nullptr;
		if (listWindow == nullptr || !BitIsSet(listWindow->winGetStyle(), GWS_SCROLL_LISTBOX))
			return TRUE;
		const ListboxData *list = (const ListboxData *)listWindow->winGetUserData();
		return list->totalHeight > list->displayHeight;
	}

	/// The thumb of a scroll bar.
	void drawScrollThumb(GameWindow *window, WinInstanceData *)
	{
		if (!isScrollBarNeeded(window->winGetParent()))
			return;
		const Page page;
		const Box b = getBox(window, page);
		page.fill(b.x + b.width * 0.25f, b.y, b.width * 0.5f, b.height, (Color)0x80FFFFFF);
	}

	void drawScrollBar(GameWindow *window, WinInstanceData *)
	{
		if (!isScrollBarNeeded(window))
			return;
		const Page page;
		const Box b = getBox(window, page);
		page.fill(b.x + b.width * 0.25f, b.y, b.width * 0.5f, b.height, (Color)0x1AFFFFFF);
	}

	void drawEntry(GameWindow *window, WinInstanceData *)
	{
		EntryData *entry = (EntryData *)window->winGetUserData();
		entry->receivedUnichar = FALSE;	// as the usual drawing does it
		const LookMap::const_iterator found = s_looks.find(window);
		if (found == s_looks.end())
			return;
		const Look &look = found->second;
		const Page page;
		const Box b = getBox(window, page);
		const Real opacity = getOpacity(window);
		GameWindow *parent = window->winGetParent();
		const Bool inCombo = parent != nullptr && BitIsSet(parent->winGetStyle(), GWS_COMBO_BOX);
		const GameWindow *focus = TheWindowManager->winGetFocus();
		const Bool hasFocus = focus == window || (inCombo && focus == parent);
		if (!inCombo)
		{
			page.fill(b.x, b.y, b.width, b.height, fade((Color)0x14FFFFFF, opacity));
			page.frame(b.x, b.y, b.width, b.height, 1.5f, hasFocus ? ACCENT : fade((Color)0x66FFFFFF, opacity));
		}

		// text typed so far, and what the input method (Chinese and others) is still composing
		UnicodeString composition;
		Int compositionCursor = 0;
		if (TheIMEManager && TheIMEManager->isAttachedTo(window) && TheIMEManager->isComposing() && !entry->secretText)
		{
			TheIMEManager->getCompositionString(composition);
			compositionCursor = TheIMEManager->getCompositionCursorPosition();
		}
		entry->constructText->setText(composition);

		GameFont *font = window->winGetFont();
		DisplayString *string = entry->secretText ? entry->sText : entry->text;
		if (string->getFont() != font)
			string->setFont(font);
		if (entry->constructText->getFont() != font)
			entry->constructText->setFont(font);

		Int x = 0, y = 0, width = 0, height = 0;
		window->winGetScreenPosition(&x, &y);
		window->winGetSize(&width, &height);
		const Int padding = page.pixels(inCombo ? 20.0f : 14.0f);
		IRegion2D clip;
		clip.lo.x = x + padding;
		clip.lo.y = y;
		clip.hi.x = x + width - padding;
		clip.hi.y = y + height;
		const Int textWidth = string->getWidth();
		const Int cursorWidth = page.pixels(2.0f);
		const Int allWidth = textWidth + entry->constructText->getWidth() + cursorWidth;
		const Int textX = clip.lo.x - max(0, allWidth - (clip.hi.x - clip.lo.x));	// the end stays visible
		const Int textY = y + (height - font->height) / 2;
		if (string->getTextLength() == 0 && composition.isEmpty() && !hasFocus && !look.hint.isEmpty())
			drawLineOfText(look.hint, font, clip.lo.x, y, clip.hi.x - clip.lo.x, height, fade(TEXT_DIM, opacity), LEFT);
		else
		{
			drawString(string, textX, textY, fade(WHITE, opacity), &clip);
			drawString(entry->constructText, textX + textWidth, textY, ACCENT, &clip);
		}
		Int cursorX = textX + textWidth;
		if (!composition.isEmpty())
			cursorX += entry->constructText->getWidth(compositionCursor);
		if (hasFocus && (timeGetTime() / 500) % 2 == 0)
			TheDisplay->drawFillRect(cursorX + 1, textY + font->height / 8, cursorWidth, font->height * 3 / 4, WHITE);
		window->winSetCursorPosition(cursorX + cursorWidth - x, 0);
		if (look.paint != nullptr)
			look.paint(window, page);
	}

	void drawCombo(GameWindow *window, WinInstanceData *)
	{
		const LookMap::iterator found = s_looks.find(window);
		if (found == s_looks.end())
			return;
		Look &look = found->second;
		const ComboBoxData *combo = (const ComboBoxData *)window->winGetUserData();
		const Page page;
		Box b = getBox(window, page);
		const Bool open = combo->listBox != nullptr && !combo->listBox->winIsHidden();
		if (open)
			b.height = getBox(combo->editBox, page).height;	// the window is higher while the list is open
		const Real opacity = getOpacity(window);
		Int x = 0, y = 0, width = 0, height = 0;
		window->winGetScreenPosition(&x, &y);
		combo->editBox->winGetSize(&width, &height);
		window->winGetSize(&width, &height);
		const Bool hot = opacity == 1.0f && hasMouse(window);
		const Real hover = getHover(look, hot && !open && (look.kind == COMBO_CELL || !look.quiet));
		if (look.kind == COMBO_CELL)
		{
			// what the player cannot change is only a value: readable, but without the sign of a list
			const Bool usable = opacity == 1.0f;
			if (!look.quiet || (usable && (hot || open)))
				page.fill(b.x, b.y, b.width, b.height, usable ? (hot ? FIELD : (Color)0x12FFFFFF) : (Color)0x08FFFFFF);
			drawHotField(page, b, hover);
			if (open)
				page.frame(b.x, b.y, b.width, b.height, 2.0f, ACCENT);
			if (usable)
				page.icon(ICON_CHEVRON_DOWN, b.x + b.width - 30.0f, b.y + (b.height - 10.0f) * 0.5f, 16.0f, 10.0f, hot || open ? WHITE : (Color)0xFF93A4B5);
			if (look.paint != nullptr)
				look.paint(window, page);
			else
				page.text(GadgetComboBoxGetText(window), b.x + 14.0f, b.y, b.width - 54.0f, b.height, 22.0f, REGULAR, WHITE);
			return;
		}

		const GameWindow *focus = TheWindowManager->winGetFocus();
		const Bool isTyping = combo->isEditable && (focus == window || focus == combo->editBox);
		page.fill(b.x, b.y, b.width, b.height, fade(FIELD, opacity));
		drawHotField(page, b, hover);
		if (combo->isEditable)
			page.frame(b.x, b.y, b.width, b.height, 1.5f, isTyping ? ACCENT : fade((Color)0x66FFFFFF, opacity));
		if (look.quiet)
			return;
		if (open)
			page.frame(b.x, b.y, b.width, b.height, 2.0f, ACCENT);
		const Bool isSmall = b.height < 50.0f;
		const Real padding = isSmall ? 14.0f : 20.0f;
		if (!combo->isEditable && look.paint == nullptr)
		{
			GameFont *font = window->winGetFont();
			drawLineOfText(GadgetComboBoxGetText(window), font, page.pixelX(b.x + padding), y, page.pixels(b.width - padding * 2.0f - 30.0f),
				page.pixels(b.height), fade(WHITE, opacity), LEFT);
		}
		page.icon(ICON_CHEVRON_DOWN, b.x + b.width - padding - 18.0f, b.y + (b.height - 12.0f) * 0.5f, 18.0f, 12.0f, fade(ACCENT, opacity));
		if (look.paint != nullptr)
			look.paint(window, page);
	}

	void drawList(GameWindow *window, WinInstanceData *)
	{
		const LookMap::const_iterator found = s_looks.find(window);
		if (found == s_looks.end())
			return;
		const Look &look = found->second;
		const ListboxData *list = (const ListboxData *)window->winGetUserData();
		const Page page;
		GameWindow *parent = window->winGetParent();
		const Bool inCombo = parent != nullptr && BitIsSet(parent->winGetStyle(), GWS_COMBO_BOX);
		Int x = 0, y = 0, width = 0, height = 0;
		window->winGetScreenPosition(&x, &y);
		window->winGetSize(&width, &height);
		if (inCombo)
			TheDisplay->drawFillRect(x, y, width, height, LIST_BACK);

		IRegion2D clip;
		clip.lo.x = x;
		clip.lo.y = y;
		clip.hi.x = x + width;
		clip.hi.y = y + height;
		const Bool hasScrollBar = list->slider != nullptr && !list->slider->winIsHidden();
		Int barWidth = 0;
		if (hasScrollBar)
		{
			Int barHeight = 0;
			list->slider->winGetSize(&barWidth, &barHeight);
		}
		const Int rowWidth = width - barWidth;
		const Int padding = inCombo ? page.pixels(getBox(parent, page).width < 300.0f ? 14.0f : 20.0f) : look.quiet ? 0 : page.pixels(10.0f);
		GameFont *font = window->winGetFont();

		const Bool isUnderMouse = inCombo || (look.arrow && hasMouse(window));	// a message box over the list takes the mouse from it
		for (Int row = 0; row < list->endPos; ++row)
		{
			const ListEntryRow &data = list->listData[row];
			const Int top = y + data.listHeight - data.height - 1 - list->displayPos;
			const Int bottom = y + data.listHeight - list->displayPos;
			if (bottom <= clip.lo.y)
				continue;
			if (top >= clip.hi.y)
				break;
			const Int visibleTop = max(top, clip.lo.y);
			const Int visibleHeight = min(bottom, clip.hi.y) - visibleTop;
			Bool selected = row == list->selectPos;
			if (list->multiSelect)
			{
				selected = FALSE;
				for (Int i = 0; list->selections[i] >= 0 && !selected; ++i)
					selected = list->selections[i] == row;
			}
			const Bool hot = isUnderMouse && isMouseOver(x, visibleTop, rowWidth, visibleHeight);
			if (selected && inCombo)
				TheDisplay->drawFillRect(x, visibleTop, rowWidth, visibleHeight, ACCENT);
			else if (selected && !look.selected)
			{
				TheDisplay->drawFillRect(x, visibleTop, rowWidth, visibleHeight, 0x24FFFFFF);
				TheDisplay->drawFillRect(x, visibleTop, page.pixels(4.0f), visibleHeight, ACCENT);
			}
			if (hot && !(selected && inCombo))
			{
				TheDisplay->drawImage(getIcon(ICON_FADE, 256, 2, 0.0f), x, visibleTop, x + rowWidth, visibleTop + visibleHeight, fade(ACCENT, 0.4f));
				TheDisplay->drawFillRect(x, visibleTop, page.pixels(6.0f), visibleHeight, ACCENT);
			}

			if (data.cell == nullptr)
				continue;
			Int cellX = x;
			Bool shifts = hot && !look.still;	// the first text of the line under the mouse goes to the right, as far as nothing is cut off
			for (Int column = 0; column < list->columns; ++column)
			{
				const ListEntryCell &cell = data.cell[column];
				const Int cellWidth = list->columns == 1 ? rowWidth : list->columnWidth[column];
				if (cell.cellType == LISTBOX_TEXT && cell.data != nullptr)
				{
					DisplayString *string = (DisplayString *)cell.data;
					const Color color = selected && inCombo ? (Color)ACCENT_TEXT : cell.color;
					const Int textX = cellX + padding + (shifts
						? clamp(0, cellWidth - padding - page.pixels(6.0f) - string->getWidth() - 1, page.pixels(12.0f)) : 0);
					shifts = shifts && string->getTextLength() == 0;
					if (BitIsSet(window->winGetStatus(), WIN_STATUS_ONE_LINE))
					{
						const Int textWidth = cellX + cellWidth - page.pixels(6.0f) - textX;
						if (visibleHeight == bottom - top)
							drawLineOfText(string->getText(), font, textX, top, textWidth, bottom - top, color, LEFT);
						else if (textWidth > 0)
						{
							IRegion2D part = clip;
							part.hi.x = cellX + cellWidth;
							drawString(getString(fitText(string->getText(), font, textWidth), font, 0, color), textX, top + (bottom - top - font->height) / 2, color, &part);
						}
					}
					else
					{
						const Int textY = top + list->rowPad / 2;
						const UnicodeString text = string->getText();
						const WideChar *nameEnd = look.quiet && text.getCharAt(0) == L'[' ? wcschr(text.str(), L']') : nullptr;
						if (nameEnd == nullptr)
							drawString(string, textX, textY, color, &clip);
						else
						{
							// the name in the color of its player, then the rest of its line and the lines below
							UnicodeString name = text;
							name.truncateTo((Int)(nameEnd - text.str()) + 1);
							DisplayString *nameString = getString(name, font, 0, color);
							drawString(nameString, cellX + padding, textY, color, &clip);
							IRegion2D part = clip;
							part.lo.x = cellX + padding + nameString->getWidth();
							part.hi.y = min(clip.hi.y, textY + font->height);
							drawString(string, cellX + padding, textY, TEXT, &part);
							part = clip;
							part.lo.y = max(clip.lo.y, textY + font->height);
							if (part.lo.y < part.hi.y && bottom > part.lo.y)
								drawString(string, cellX + padding, textY, TEXT, &part);
						}
					}
				}
				else if (cell.cellType == LISTBOX_IMAGE && cell.data != nullptr)
				{
					const Image *image = (const Image *)cell.data;
					const Int w = cell.width > 0 ? cell.width : image->getImageWidth();
					const Int h = cell.height > 0 ? cell.height : image->getImageHeight();
					const Int left = cellX + max(0, (cellWidth - w) / 2);
					const Int imageTop = top + (bottom - top - h) / 2;
					TheDisplay->setClipRegion(&clip);
					TheDisplay->drawImage(image, left, imageTop, left + w, imageTop + h, cell.color);
					TheDisplay->enableClipping(FALSE);
				}
				cellX += cellWidth;
			}
		}
		if (look.paint != nullptr)
			look.paint(window, page);
	}

	void drawNothing(GameWindow *, WinInstanceData *)
	{
	}

	void dressScrollBar(ListboxData *list, const Page &page)
	{
		if (list->slider == nullptr)
			return;
		const Int width = page.pixels(14.0f);
		Int unused = 0, height = 0;
		list->slider->winGetSize(&unused, &height);
		list->slider->winSetSize(width, height);
		list->slider->winSetDrawFunc(drawScrollBar);
		GameWindow *thumb = list->slider->winGetChild();
		if (thumb != nullptr)
		{
			thumb->winSetSize(width, page.pixels(44.0f));
			thumb->winSetDrawFunc(drawScrollThumb);
		}
		// no buttons with arrows: the wheel and the bar do it
		GameWindow *buttons[2] = { list->upButton, list->downButton };
		for (Int i = 0; i < 2; ++i)
		{
			if (buttons[i] == nullptr)
				continue;
			buttons[i]->winSetSize(0, 0);
			buttons[i]->winSetDrawFunc(drawNothing);
		}
	}

	/// rowHeight: of a line in units, 0: as high as the text.
	void dressList(GameWindow *window, GameFont *font, Real rowHeight, const Page &page)
	{
		ListboxData *list = (ListboxData *)window->winGetUserData();
		list->rowPad = rowHeight > 0.0f ? max(0, page.pixels(rowHeight) - font->height - 1) : page.pixels(6.0f);
		dressScrollBar(list, page);
		window->winSetFont(font);
		window->winSetDrawFunc(drawList);
		Int width = 0, height = 0;
		window->winGetSize(&width, &height);
		window->winSetSize(width, height);	// counts the lines again
	}
}

Look &dress(GameWindow *window, Kind kind)
{
	static Look s_none;
	if (window == nullptr)
	{
		s_none = Look();
		return s_none;
	}
	Look &look = s_looks[window];
	const Real hover = look.hover;
	const UnsignedInt hoverTime = look.hoverTime;
	look = Look();
	look.kind = kind;
	look.hover = hover;	// the light stays when a click dresses the screen anew
	look.hoverTime = hoverTime;
	window->winSetTooltip(UnicodeString::TheEmptyString);	// the new look has these words as a hint on the page

	const Page page;
	// The frames and pictures of the old look are not wanted, and the control must know when the mouse is over it.
	window->winClearStatus(WIN_STATUS_SEE_THRU | WIN_STATUS_BORDER);
	if (kind != PAGE && kind != NONE)
		BitSet(window->winGetInstanceData()->m_style, GWS_MOUSE_TRACK);

	switch (kind)
	{
		case NONE:
			window->winSetDrawFunc(drawNothing);
			break;

		case PROGRESS:
			window->winSetDrawFunc(drawProgress);
			break;

		case SWITCH:
		case SWITCH_SMALL:
			window->winSetDrawFunc(drawSwitch);
			break;

		case SLIDER:
		case SLIDER_SMALL:
			window->winSetDrawFunc(drawSlider);
			window->winSetInputFunc(sliderInput);
			if (window->winGetChild() != nullptr)
				window->winGetChild()->winHide(TRUE);
			break;

		case ENTRY:
			window->winSetFont(getFont(page.pixels(24.0f), REGULAR));
			window->winSetDrawFunc(drawEntry);
			break;

		case LIST:
			dressList(window, getFont(page.pixels(22.0f), REGULAR), 0.0f, page);
			break;

		case COMBO:
		case COMBO_CELL:
		{
			ComboBoxData *combo = (ComboBoxData *)window->winGetUserData();
			Int width = 0, height = 0;
			window->winGetSize(&width, &height);
			const Bool isSmall = height < page.pixels(50.0f);
			GameFont *font = getFont(page.pixels(kind == COMBO_CELL ? 22.0f : isSmall ? 23.0f : 25.0f), REGULAR);
			window->winSetFont(font);
			window->winSetDrawFunc(drawCombo);
			combo->dropDownButton->winSetSize(page.pixels(isSmall ? 40.0f : 56.0f), height);
			combo->dropDownButton->winSetDrawFunc(drawNothing);
			Look &edit = s_looks[combo->editBox];
			edit = Look();
			edit.kind = ENTRY;
			combo->editBox->winClearStatus(WIN_STATUS_SEE_THRU | WIN_STATUS_BORDER);
			combo->editBox->winSetDrawFunc(combo->isEditable ? drawEntry : drawNothing);
			Look &listLook = s_looks[combo->listBox];
			listLook = Look();
			listLook.kind = LIST;
			combo->listBox->winClearStatus(WIN_STATUS_SEE_THRU | WIN_STATUS_BORDER);
			combo->listBox->winSetStatus(WIN_STATUS_ONE_LINE);
			dressList(combo->listBox, font, isSmall ? 42.0f : 46.0f, page);
			window->winSetSize(width, height);	// puts the parts to their places

			// the open list ends above the lower edge of the screen
			Int x = 0, y = 0;
			window->winGetScreenPosition(&x, &y);
			const Int rowHeight = page.pixels(isSmall ? 42.0f : 46.0f);
			const Int room = ((Int)TheDisplay->getHeight() - y - height - page.pixels(8.0f)) / rowHeight;
			combo->maxDisplay = clamp(2, room, 12);
			break;
		}

		default:
			window->winSetDrawFunc(drawButton);
			break;
	}
	return look;
}

Look *getLook(GameWindow *window)
{
	// an old screen may have a window at the address of a dressed one that is gone
	const GameWinDrawFunc draw = window != nullptr ? window->winGetDrawFunc() : nullptr;
	if (draw != drawButton && draw != drawSwitch && draw != drawSlider && draw != drawProgress && draw != drawEntry
		&& draw != drawCombo && draw != drawList && draw != drawNothing)
		return nullptr;
	const LookMap::iterator found = s_looks.find(window);
	return found != s_looks.end() ? &found->second : nullptr;
}

void setRowHeight(GameWindow *list, Real height)
{
	const Page page;
	if (getLook(list) != nullptr && list->winGetFont() != nullptr)
		dressList(list, list->winGetFont(), height, page);
}

void setColumns(GameWindow *list, const Int *percent, Int count)
{
	if (getLook(list) == nullptr)
		return;
	GadgetListBoxReset(list);	// the cells of a line are as many as the columns
	ListboxData *data = (ListboxData *)list->winGetUserData();
	delete[] data->columnWidth;
	delete[] data->columnWidthPercentage;
	data->columns = (Short)count;
	data->columnWidth = NEW Int[count];
	data->columnWidthPercentage = NEW Int[count];
	for (Int i = 0; i < count; ++i)
		data->columnWidthPercentage[i] = percent[i];
	Int width = 0, height = 0;
	list->winGetSize(&width, &height);
	list->winSetSize(width, height);	// counts the widths in pixels
}

static GameWindow *createGadget(GameWindow *parent, const char *name, UnsignedInt style)
{
	const NameKeyType id = TheNameKeyGenerator->nameToKey(name);
	GameWindow *gadget = TheWindowManager->winGetWindowFromId(parent, id);
	if (gadget != nullptr)
		return gadget;
	WinInstanceData instData;
	instData.init();
	BitSet(instData.m_style, style | GWS_MOUSE_TRACK);
	instData.m_owner = parent;
	if (style == GWS_CHECK_BOX)
		gadget = TheWindowManager->gogoGadgetCheckbox(parent, WIN_STATUS_ENABLED, 0, 0, 10, 10, &instData, nullptr, FALSE);
	else if (style == GWS_HORZ_SLIDER)
	{
		SliderData sliderData = {};
		gadget = TheWindowManager->gogoGadgetSlider(parent, WIN_STATUS_ENABLED, 0, 0, 10, 10, &instData, &sliderData, nullptr, FALSE);
	}
	else
		gadget = TheWindowManager->gogoGadgetPushButton(parent, WIN_STATUS_ENABLED, 0, 0, 10, 10, &instData, nullptr, FALSE);
	if (gadget != nullptr)
		gadget->winSetWindowId(id);
	return gadget;
}

Real getHeartButtonWidth(const Page &page, const UnicodeString &title)
{
	return HEART_PADDING + HEART_WIDTH + HEART_GAP + page.textWidth(title, HEART_TEXT, REGULAR) + HEART_PADDING;
}

GameWindow *createButton(GameWindow *parent, const char *name)
{
	return createGadget(parent, name, GWS_PUSH_BUTTON);
}

GameWindow *createCheckBox(GameWindow *parent, const char *name)
{
	return createGadget(parent, name, GWS_CHECK_BOX);
}

GameWindow *createSlider(GameWindow *parent, const char *name, Int minValue, Int maxValue)
{
	GameWindow *slider = createGadget(parent, name, GWS_HORZ_SLIDER);
	if (slider != nullptr)
		TheWindowManager->winSendSystemMsg(slider, GSM_SET_MIN_MAX, minValue, maxValue);
	return slider;
}

GameWindow *createComboBox(GameWindow *parent, const char *name, Int maxLines)
{
	const NameKeyType id = TheNameKeyGenerator->nameToKey(name);
	GameWindow *gadget = TheWindowManager->winGetWindowFromId(parent, id);
	if (gadget != nullptr)
		return gadget;
	WinInstanceData instData;
	instData.init();
	BitSet(instData.m_style, GWS_COMBO_BOX | GWS_MOUSE_TRACK);
	instData.m_owner = parent;
	ComboBoxData data;
	memset(&data, 0, sizeof(data));
	data.maxDisplay = maxLines;
	data.maxChars = 64;
	// the parts take these two over and delete them
	data.entryData = NEW EntryData;
	memset(data.entryData, 0, sizeof(EntryData));
	data.entryData->maxTextLen = (Short)data.maxChars;
	data.listboxData = NEW ListboxData;
	memset(data.listboxData, 0, sizeof(ListboxData));
	data.listboxData->listLength = (Short)maxLines;
	data.listboxData->scrollBar = TRUE;
	data.listboxData->forceSelect = TRUE;
	data.listboxData->columns = 1;
	gadget = TheWindowManager->gogoGadgetComboBox(parent, WIN_STATUS_ENABLED, 0, 0, 300, 40, &instData, &data, nullptr, FALSE);
	if (gadget != nullptr)
		gadget->winSetWindowId(id);
	return gadget;
}

GameWindow *createEntry(GameWindow *parent, const char *name, Int maxLetters)
{
	const NameKeyType id = TheNameKeyGenerator->nameToKey(name);
	GameWindow *gadget = TheWindowManager->winGetWindowFromId(parent, id);
	if (gadget != nullptr)
		return gadget;
	WinInstanceData instData;
	instData.init();
	BitSet(instData.m_style, GWS_ENTRY_FIELD | GWS_MOUSE_TRACK | GWS_TAB_STOP);
	instData.m_owner = parent;
	EntryData data;
	memset(&data, 0, sizeof(data));
	data.maxTextLen = (Short)maxLetters;
	gadget = TheWindowManager->gogoGadgetTextEntry(parent, WIN_STATUS_ENABLED, 0, 0, 10, 10, &instData, &data, nullptr, FALSE);
	if (gadget != nullptr)
		gadget->winSetWindowId(id);
	return gadget;
}

GameWindow *createList(GameWindow *parent, const char *name, Int maxLines)
{
	const NameKeyType id = TheNameKeyGenerator->nameToKey(name);
	GameWindow *gadget = TheWindowManager->winGetWindowFromId(parent, id);
	if (gadget != nullptr)
		return gadget;
	WinInstanceData instData;
	instData.init();
	BitSet(instData.m_style, GWS_SCROLL_LISTBOX | GWS_MOUSE_TRACK);
	instData.m_owner = parent;
	ListboxData data;
	memset(&data, 0, sizeof(data));
	data.listLength = (Short)maxLines;
	data.columns = 1;
	data.scrollBar = TRUE;
	data.audioFeedback = TRUE;
	// not smaller: the parts of the scroll bar are made for this size and then follow it
	gadget = TheWindowManager->gogoGadgetListBox(parent, WIN_STATUS_ENABLED | WIN_STATUS_ONE_LINE, 0, 0, 300, 300, &instData, &data, nullptr, FALSE);
	if (gadget != nullptr)
		gadget->winSetWindowId(id);
	return gadget;
}

void setHint(GameWindow *window, const UnicodeString &hint)
{
	const LookMap::iterator found = s_looks.find(window);
	if (found != s_looks.end())
		found->second.hint = hint;
}

void hideAll(GameWindow *parent)
{
	if (parent == nullptr)
		return;
	for (GameWindow *child = parent->winGetChild(); child != nullptr; child = child->winGetNext())
		child->winHide(TRUE);
}

Image *createPicture(const char *name, Int width, Int height)
{
	std::vector<UnsignedInt> source;
	std::vector<UnsignedInt> fitting;
	Int sourceWidth = 0;
	Int sourceHeight = 0;
	if (width <= 0 || height <= 0 || !TheDisplay->readPicture(name, sourceWidth, sourceHeight, source))
		return nullptr;
	resizePicture(source, sourceWidth, sourceHeight, fitting, width, height);
	return TheDisplay->createColorImage(width, height, &fitting[0]);
}

const Image *getLogo()
{
	return TheMappedImageCollection->findImageByName("GeneralsLogo");
}

void shutdown()
{
	for (TextMap::iterator it = s_strings.begin(); it != s_strings.end(); ++it)
		TheDisplayStringManager->freeDisplayString(it->second.string);
	s_strings.clear();
	for (IconMap::iterator it = s_icons.begin(); it != s_icons.end(); ++it)
	{
		if (it->second != nullptr)
			TheDisplay->freeMaskImage(it->second);
	}
	s_icons.clear();
	s_looks.clear();
}

} // namespace MenuStyle
