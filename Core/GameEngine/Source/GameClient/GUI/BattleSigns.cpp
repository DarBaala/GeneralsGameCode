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

#include "GameClient/BattleSigns.h"

#include "GameClient/Display.h"
#include "GameClient/MenuStyle.h"

#include <map>
#include <vector>

using MenuStyle::Page;

namespace BattleSigns
{

namespace
{
	const Real FIELD = 26.0f;
	const Real UP_ = -1.0f;	///< the pen is lifted, or the next shape begins
	const Real END = -2.0f;

	const Real s_warning[] = { 13,3, 24,22, 2,22, 13,3, UP_,0, 13,10, 13,15, UP_,0, 13,18.6f, 13,18.8f, END };
	const Real s_done[] = { 4,14, 10,20, 22,6, END };
	const Real s_spotted[] = { 2,13, 5,9.6f, 9,7.5f, 13,7, 17,7.5f, 21,9.6f, 24,13, 21,16.4f, 17,18.5f, 13,19, 9,18.5f, 5,16.4f, 2,13, UP_,0, 13,12, 13,14, END };
	const Real s_flag[] = { 6,24, 6,4, 21,4, 17,9, 21,14, 6,14, END };
	const Real s_chat[] = { 3,4, 23,4, 23,18, 12,18, 7,23, 7,18, 3,18, 3,4, END };
	const Real s_menu[] = { 3,6, 23,6, UP_,0, 3,13, 23,13, UP_,0, 3,20, 23,20, END };
	const Real s_worker[] = { 4,22, 14,12, UP_,0, 10,5, 20,15, 23,12, 16,5, 14.2f,3.9f, 12,3.9f, 10,5, END };
	const Real s_fold[] = { 5,9, 13,17, 21,9, UP_,0, 5,22, 21,22, END };
	const Real s_unfold[] = { 4,21, 22,21, UP_,0, 5,14, 13,6, 21,14, END };

	const Real s_star[] = { 13,0, 16.21f,8.58f, 25.36f,8.98f, 18.19f,14.69f, 20.64f,23.52f, 13,18.46f, 5.36f,23.52f, 7.81f,14.69f, 0.64f,8.98f, 9.79f,8.58f, 13,0, END };
	const Real s_bolt[] = { 15,1.5f, 4.5f,15, 12,15, 10.5f,24.5f, 21.5f,10.5f, 14,10.5f, 15,1.5f, END };
	const Real s_corner[] = { 26,0, 26,26, 0,26, 26,0, END };
	const Real s_up[] = { 13,2, 25,22, 1,22, 13,2, END };
	const Real s_hatch[] = { 0,13, 13,0, 26,0, 0,26, 0,13, UP_,0, 26,13, 26,26, 13,26, 26,13, END };
	const Real s_lock[] = { 5,12, 7,12, 7,8.5f, 8.6f,4.9f, 13,3, 17.4f,4.9f, 19,8.5f, 19,12, 21,12, 21,23, 5,23, 5,12, UP_,0, 9.6f,12, 16.4f,12, 16.4f,8.6f, 15.4f,6.4f, 13,5.6f, 10.6f,6.4f, 9.6f,8.6f, 9.6f,12, END };

	const Real *const s_signs[SIGN_COUNT] = { s_warning, s_done, s_spotted, s_flag, s_chat, s_menu, s_worker, s_fold, s_unfold,
		s_star, s_bolt, s_corner, s_up, s_hatch, s_lock };

	typedef std::map<std::pair<Int, Int>, Image *> ImageMap;
	ImageMap s_images;

	struct Ring
	{
		Int size;
		Int thickness;
		Int part;
		Image *image;
	};
	std::vector<Ring> s_rings;
	const size_t MAX_RINGS = 8;	///< the full rings and those of the moment, a new one for each percent

	Real distanceToLine(Real x, Real y, const Real *a, const Real *b)
	{
		const Real dx = b[0] - a[0];
		const Real dy = b[1] - a[1];
		const Real part = clamp(0.0f, ((x - a[0]) * dx + (y - a[1]) * dy) / max(0.0001f, dx * dx + dy * dy), 1.0f);
		const Real ox = x - (a[0] + part * dx);
		const Real oy = y - (a[1] + part * dy);
		return sqrtf(ox * ox + oy * oy);
	}

	/// The distance to the nearest line. inside: is the point in the shape (an even number of edges beside it means no).
	Real distanceToSign(const Real *points, Real x, Real y, Bool &inside)
	{
		Real distance = FIELD;
		inside = FALSE;
		for (const Real *point = points; point[2] != END; point += 2)
		{
			if (point[0] == UP_ || point[2] == UP_)
				continue;
			distance = min(distance, distanceToLine(x, y, point, point + 2));
			if ((point[1] > y) != (point[3] > y) && x < point[0] + (y - point[1]) / (point[3] - point[1]) * (point[2] - point[0]))
				inside = !inside;
		}
		return distance;
	}

	const Image *getImage(Sign sign, Int size)
	{
		const std::pair<Int, Int> key(sign, size);
		const ImageMap::const_iterator found = s_images.find(key);
		if (found != s_images.end())
			return found->second;

		const Bool filled = sign >= STAR;
		std::vector<UnsignedByte> opacity(size * size);
		const Real scale = FIELD / (Real)size;
		const Real halfPen = max(1.2f, 0.65f * scale);
		for (Int y = 0; y < size; ++y)
		{
			for (Int x = 0; x < size; ++x)
			{
				Bool inside = FALSE;
				Real distance = distanceToSign(s_signs[sign], ((Real)x + 0.5f) * scale, ((Real)y + 0.5f) * scale, inside);
				if (filled)
					distance = inside ? distance : -distance;
				else
					distance = halfPen - distance;
				opacity[y * size + x] = (UnsignedByte)(255.0f * clamp(0.0f, distance / scale + 0.5f, 1.0f));
			}
		}
		Image *image = TheDisplay->createMaskImage(size, size, &opacity[0]);
		s_images[key] = image;
		return image;
	}

	const Image *getRingImage(Int size, Int thickness, Int part)
	{
		for (size_t i = 0; i < s_rings.size(); ++i)
		{
			if (s_rings[i].size == size && s_rings[i].thickness == thickness && s_rings[i].part == part)
				return s_rings[i].image;
		}
		std::vector<UnsignedByte> opacity(size * size);
		const Real middle = (Real)size * 0.5f;
		const Real radius = middle - (Real)thickness * 0.5f;
		const Real end = (Real)part / 1000.0f * 2.0f * PI;
		for (Int y = 0; y < size; ++y)
		{
			for (Int x = 0; x < size; ++x)
			{
				const Real dx = (Real)x + 0.5f - middle;
				const Real dy = (Real)y + 0.5f - middle;
				const Real distance = sqrtf(dx * dx + dy * dy);
				Real cover = clamp(0.0f, (Real)thickness * 0.5f - fabsf(distance - radius) + 0.5f, 1.0f);
				if (cover > 0.0f && part < 1000)
				{
					Real angle = atan2f(dx, -dy);
					if (angle < 0.0f)
						angle += 2.0f * PI;
					// the soft edge at both ends, measured in pixels along the ring
					cover *= clamp(0.0f, (end - angle) * distance + 0.5f, 1.0f);
				}
				opacity[y * size + x] = (UnsignedByte)(255.0f * cover);
			}
		}
		if (s_rings.size() >= MAX_RINGS)
		{
			TheDisplay->freeMaskImage(s_rings[0].image);
			s_rings.erase(s_rings.begin());
		}
		Ring ring;
		ring.size = size;
		ring.thickness = thickness;
		ring.part = part;
		ring.image = TheDisplay->createMaskImage(size, size, &opacity[0]);
		s_rings.push_back(ring);
		return ring.image;
	}
}

void draw(const Page &page, Sign sign, Real x, Real y, Real size, Color color)
{
	const Int pixels = max(sign >= STAR ? 5 : 8, page.pixels(size));
	const Image *image = getImage(sign, pixels);
	const Int left = page.pixelX(x);
	const Int top = page.pixelY(y);
	if (image != nullptr)
		TheDisplay->drawImage(image, left, top, left + pixels, top + pixels, color);
}

void drawRing(const Page &page, Real centerX, Real centerY, Real size, Real thickness, Real part, Color color)
{
	const Int thousandths = clamp(0, (Int)(part * 1000.0f + 0.5f), 1000);
	if (thousandths == 0)
		return;
	const Int pixels = page.pixels(size);
	const Image *image = getRingImage(pixels, page.pixels(thickness), thousandths);
	const Int left = page.pixelX(centerX - size * 0.5f);
	const Int top = page.pixelY(centerY - size * 0.5f);
	if (image != nullptr)
		TheDisplay->drawImage(image, left, top, left + pixels, top + pixels, color);
}

void freeResources()
{
	if (TheDisplay != nullptr)
	{
		for (ImageMap::iterator it = s_images.begin(); it != s_images.end(); ++it)
			TheDisplay->freeMaskImage(it->second);
		for (size_t i = 0; i < s_rings.size(); ++i)
			TheDisplay->freeMaskImage(s_rings[i].image);
	}
	s_images.clear();
	s_rings.clear();
}

}
