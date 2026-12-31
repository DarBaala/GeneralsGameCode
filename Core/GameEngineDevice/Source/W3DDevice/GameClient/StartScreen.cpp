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

#include "W3DDevice/GameClient/StartScreen.h"

#include "Common/FrameShots.h"
#include "Common/GameChoice.h"
#include "Common/GlobalData.h"
#include "Common/NmtegVersion.h"
#include "GameClient/Display.h"
#include "GameClient/GameText.h"
#include "GameClient/Image.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "WW3D2/ww3d.h"
#include "WW3D2/Backend/DX12/dx12device.h"
#include "W3DDevice/GameClient/W3DDisplay.h"

#include <stb_image.h>

namespace
{
	const UnsignedInt BACK = 0xFF060C14;
	const Real LEFT = 96.0f;
	const Real COLUMN = 420.0f;
	const Real COLUMN_ART = 480.0f;			///< the big picture begins here

	Int toPixels(Real length)
	{
		return (Int)floorf(length + 0.5f);
	}

	struct Pixels
	{
		Pixels() : width(0), height(0) {}
		Int width, height;
		std::vector<UnsignedInt> data;
	};

	Bool readFile(const char *path, std::vector<UnsignedByte> &bytes)
	{
		FILE *file = fopen(path, "rb");
		if (file == nullptr)
			return FALSE;
		fseek(file, 0, SEEK_END);
		const long size = ftell(file);
		fseek(file, 0, SEEK_SET);
		if (size > 0)
			bytes.resize(size);
		const Bool ok = size > 0 && fread(&bytes[0], 1, size, file) == (size_t)size;
		fclose(file);
		return ok;
	}

	Bool decode(const UnsignedByte *bytes, size_t size, Pixels &pixels)
	{
		int channels = 0;
		unsigned char *data = stbi_load_from_memory(bytes, (int)size, &pixels.width, &pixels.height, &channels, 4);
		if (data == nullptr)
			return FALSE;
		pixels.data.resize((size_t)pixels.width * pixels.height);
		for (size_t i = 0; i < pixels.data.size(); ++i)
			pixels.data[i] = ((UnsignedInt)data[i * 4 + 3] << 24) | (data[i * 4] << 16) | (data[i * 4 + 1] << 8) | data[i * 4 + 2];
		stbi_image_free(data);
		return TRUE;
	}

	/// The splash the game shipped with.
	Bool readBitmap(const char *path, Pixels &pixels)
	{
		HBITMAP bitmap = (HBITMAP)LoadImageA(nullptr, path, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
		BITMAP info;
		if (bitmap == nullptr || GetObject(bitmap, sizeof(info), &info) == 0)
			return FALSE;
		pixels.width = info.bmWidth;
		pixels.height = info.bmHeight;
		pixels.data.resize((size_t)pixels.width * pixels.height);
		BITMAPINFO format = {};
		format.bmiHeader.biSize = sizeof(format.bmiHeader);
		format.bmiHeader.biWidth = pixels.width;
		format.bmiHeader.biHeight = -pixels.height;
		format.bmiHeader.biPlanes = 1;
		format.bmiHeader.biBitCount = 32;
		HDC dc = CreateCompatibleDC(nullptr);
		const Bool ok = GetDIBits(dc, bitmap, 0, pixels.height, &pixels.data[0], &format, DIB_RGB_COLORS) != 0;
		DeleteDC(dc);
		DeleteObject(bitmap);
		return ok;
	}

	Bool isRussian()
	{
		return TheGameText != nullptr ? MenuText::isRussian() : GameChoice::isLastTextRussian();
	}

	Bool readArt(Pixels &art)
	{
		const char *const old = GameChoice::getSplashFile();
		// the name of the game in this picture is a part of it
		AsciiString path = isRussian() || GetFileAttributesA("StartScreen_ZeroHour_EN.jpg") == INVALID_FILE_ATTRIBUTES
			? "StartScreen_ZeroHour.jpg" : "StartScreen_ZeroHour_EN.jpg";
		if (old != nullptr)
		{
			path = old;
			path.truncateTo((Int)(strrchr(old, '\\') + 1 - old));
			path.concat("StartScreen_Contra.jpg");
		}
		std::vector<UnsignedByte> bytes;
		if (readFile(path.str(), bytes) && decode(&bytes[0], bytes.size(), art))
			return TRUE;
		if (old != nullptr)
			return readBitmap(old, art);
		return readBitmap("Install_Final_ZeroHour.bmp", art) || readBitmap("Install_Final.bmp", art);
	}

	Bool readLogo(Pixels &logo)
	{
		const HRSRC resource = FindResourceA(nullptr, "PICTURE_LOGO", RT_RCDATA);
		const HGLOBAL data = resource != nullptr ? LoadResource(nullptr, resource) : nullptr;
		return data != nullptr && decode((const UnsignedByte *)LockResource(data), SizeofResource(nullptr, resource), logo);
	}

	/// Half the size, for pictures that are drawn much smaller than they are.
	void halve(Pixels &pixels)
	{
		Pixels half;
		half.width = pixels.width / 2;
		half.height = pixels.height / 2;
		half.data.resize((size_t)half.width * half.height);
		for (Int y = 0; y < half.height; ++y)
		{
			for (Int x = 0; x < half.width; ++x)
			{
				const UnsignedInt *p = &pixels.data[(size_t)y * 2 * pixels.width + x * 2];
				const UnsignedInt four[4] = { p[0], p[1], p[pixels.width], p[pixels.width + 1] };
				UnsignedInt a = 0, r = 0, g = 0, b = 0;
				for (Int i = 0; i < 4; ++i)
				{
					const UnsignedInt opacity = four[i] >> 24;
					a += opacity;
					r += ((four[i] >> 16) & 255) * opacity;
					g += ((four[i] >> 8) & 255) * opacity;
					b += (four[i] & 255) * opacity;
				}
				half.data[(size_t)y * half.width + x] = a == 0 ? 0 : ((a / 4) << 24) | ((r / a) << 16) | ((g / a) << 8) | (b / a);
			}
		}
		pixels = half;
	}

	/// 0..256 between two pixels
	UnsignedInt mix(UnsignedInt from, UnsignedInt to, UnsignedInt part)
	{
		const UnsignedInt low = ((from & 0x00FF00FF) * (256 - part) + (to & 0x00FF00FF) * part) >> 8;
		const UnsignedInt high = ((from >> 8) & 0x00FF00FF) * (256 - part) + ((to >> 8) & 0x00FF00FF) * part;
		return (low & 0x00FF00FF) | (high & 0xFF00FF00);
	}

	/// Draws the picture over the pixels. columnOpacity and rowOpacity (0..256) may be null, else one for each pixel of the target.
	void drawPicture(Pixels &source, UnsignedInt *target, Int width, Int height, Int left, Int top, Int drawWidth, Int drawHeight,
		const std::vector<UnsignedInt> *columnOpacity, const std::vector<UnsignedInt> *rowOpacity)
	{
		while (source.width >= drawWidth * 2 && source.height >= drawHeight * 2)
			halve(source);
		struct Step { Int first, second; UnsignedInt part; };
		std::vector<Step> columns(drawWidth);
		for (Int x = 0; x < drawWidth; ++x)
		{
			const Real at = clamp(0.0f, ((Real)x + 0.5f) * (Real)source.width / (Real)drawWidth - 0.5f, (Real)(source.width - 1));
			columns[x].first = (Int)at;
			columns[x].second = min((Int)at + 1, source.width - 1);
			columns[x].part = (UnsignedInt)((at - (Real)(Int)at) * 256.0f);
		}
		for (Int y = max(0, -top); y < drawHeight && top + y < height; ++y)
		{
			const Real at = clamp(0.0f, ((Real)y + 0.5f) * (Real)source.height / (Real)drawHeight - 0.5f, (Real)(source.height - 1));
			const UnsignedInt *upper = &source.data[(size_t)(Int)at * source.width];
			const UnsignedInt *lower = &source.data[(size_t)min((Int)at + 1, source.height - 1) * source.width];
			const UnsignedInt part = (UnsignedInt)((at - (Real)(Int)at) * 256.0f);
			UnsignedInt *line = target + (size_t)(top + y) * width;
			const UnsignedInt row = rowOpacity != nullptr ? (*rowOpacity)[top + y] : 256;
			for (Int x = max(0, -left); x < drawWidth && left + x < width; ++x)
			{
				const Step &step = columns[x];
				const UnsignedInt pixel = mix(mix(upper[step.first], upper[step.second], step.part), mix(lower[step.first], lower[step.second], step.part), part);
				UnsignedInt opacity = pixel >> 24;
				opacity += opacity >> 7;
				if (columnOpacity != nullptr)
					opacity = opacity * (*columnOpacity)[left + x] / 256 * row / 256;
				line[left + x] = mix(line[left + x], pixel, opacity) | 0xFF000000;
			}
		}
	}

	/// The dark part under the texts, by the distance from the left edge.
	Real getShade(Real x)
	{
		static const Real s_x[5] = { 0.0f, 500.0f, 580.0f, 680.0f, 760.0f };
		static const Real s_shade[5] = { 0.95f, 0.93f, 0.72f, 0.2f, 0.0f };
		for (Int i = 1; i < 5; ++i)
		{
			if (x < s_x[i])
				return s_shade[i - 1] + (s_shade[i] - s_shade[i - 1]) * (x - s_x[i - 1]) / (s_x[i] - s_x[i - 1]);
		}
		return 0.0f;
	}

	Real getFade(Real distance, Real length)
	{
		return clamp(0.0f, distance / length, 1.0f);
	}

	/// Text on the picture. All lengths are units of the page.
	class Writer
	{
	public:
		Writer(HDC dc, Real scale) : m_dc(dc), m_scale(scale) {}

		/// Returns the height of the lines.
		Real write(const WideChar *text, Real x, Real y, Real width, Real size, Real lineHeight, const char *font, COLORREF color, Bool draw = TRUE)
		{
			HFONT handle = CreateFontA(-toPixels(size * m_scale), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
				CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, font);
			HGDIOBJ old = SelectObject(m_dc, handle);
			SetTextColor(m_dc, color);
			SetBkMode(m_dc, TRANSPARENT);
			TEXTMETRICW metric;
			GetTextMetricsW(m_dc, &metric);
			const Int room = toPixels(width * m_scale);
			Int lines = 0;
			std::wstring line;
			for (const WideChar *p = text; ; )
			{
				// one word more, as long as it fits
				const WideChar *end = p;
				while (*end != L'\0' && *end != L' ' && *end != L'\n')
					++end;
				std::wstring longer = line;
				if (!longer.empty())
					longer += L' ';
				longer.append(p, end);
				SIZE extent = {};
				GetTextExtentPoint32W(m_dc, longer.c_str(), (int)longer.length(), &extent);
				const Bool fits = extent.cx <= room || line.empty();
				if (fits)
				{
					line = longer;
					p = *end == L' ' ? end + 1 : end;
				}
				if (!fits || *end == L'\n' || *end == L'\0')
				{
					const Real top = y + lines * lineHeight;
					if (draw)
						TextOutW(m_dc, toPixels(x * m_scale), toPixels((top + lineHeight * 0.5f) * m_scale) - metric.tmHeight / 2, line.c_str(), (int)line.length());
					++lines;
					line.clear();
					if (fits && *end == L'\0')
						break;
					if (fits)
						p = end + 1;
				}
			}
			SelectObject(m_dc, old);
			DeleteObject(handle);
			return lines * lineHeight;
		}

	private:
		HDC m_dc;
		Real m_scale;
	};

	/// The bitmap and its pixels. status: START_GAME, or COUNT for none.
	HBITMAP compose(Int width, Int height, MenuText::Id status, UnsignedInt *&pixels)
	{
		BITMAPINFO format = {};
		format.bmiHeader.biSize = sizeof(format.bmiHeader);
		format.bmiHeader.biWidth = width;
		format.bmiHeader.biHeight = -height;
		format.bmiHeader.biPlanes = 1;
		format.bmiHeader.biBitCount = 32;
		void *bits = nullptr;
		HBITMAP bitmap = width > 0 && height > 0 ? CreateDIBSection(nullptr, &format, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
		if (bitmap == nullptr)
			return nullptr;
		pixels = (UnsignedInt *)bits;
		std::fill(pixels, pixels + (size_t)width * height, BACK);

		const Real scale = min((Real)width / MenuStyle::PAGE_WIDTH, (Real)height / MenuStyle::PAGE_HEIGHT);
		const Real pageWidth = (Real)width / scale;
		const Real pageHeight = (Real)height / scale;

		// The picture fills the height. On a screen of 4:3 it would lose its right part, so there it fills the room beside the texts.
		const Real room = pageWidth - COLUMN_ART;
		Real artHeight = pageHeight;
		Real artWidth = artHeight * 4.0f / 3.0f;
		Real artLeft = pageWidth - artWidth;
		if (artWidth <= room)
			artLeft = COLUMN_ART + (room - artWidth) * 0.5f;
		else if (artLeft < COLUMN_ART - 200.0f)
		{
			artLeft = COLUMN_ART;
			artWidth = room;
			artHeight = room * 0.75f;
		}
		const Real artTop = (pageHeight - artHeight) * 0.5f;
		const Real shadeLeft = max(0.0f, artLeft - COLUMN_ART);
		const Bool fadeRight = artLeft + artWidth < pageWidth - 2.0f;
		const Bool fadeRows = artHeight < pageHeight - 2.0f;
		std::vector<UnsignedInt> columns(width);
		for (Int x = 0; x < width; ++x)
		{
			const Real at = ((Real)x + 0.5f) / scale;
			Real opacity = getFade(at - artLeft, 170.0f) * (1.0f - getShade(at - shadeLeft));
			if (fadeRight)
				opacity *= getFade(artLeft + artWidth - at, 170.0f);
			columns[x] = (UnsignedInt)(opacity * 256.0f);
		}
		std::vector<UnsignedInt> rows(height, 256);
		for (Int y = 0; y < height && fadeRows; ++y)
		{
			const Real at = ((Real)y + 0.5f) / scale;
			rows[y] = (UnsignedInt)(getFade(at - artTop, 130.0f) * getFade(artTop + artHeight - at, 130.0f) * 256.0f);
		}
		Pixels art;
		if (readArt(art))
			drawPicture(art, pixels, width, height, toPixels(artLeft * scale), toPixels(artTop * scale), toPixels(artWidth * scale), toPixels(artHeight * scale), &columns, &rows);
		Pixels logo;
		if (readLogo(logo))
			drawPicture(logo, pixels, width, height, toPixels(LEFT * scale), toPixels(64.0f * scale), toPixels(COLUMN * scale),
				toPixels(COLUMN * scale * (Real)logo.height / (Real)logo.width), nullptr, nullptr);

		HDC dc = CreateCompatibleDC(nullptr);
		HGDIOBJ old = SelectObject(dc, bitmap);
		Writer writer(dc, scale);
		const Bool russian = isRussian();
		UnicodeString version;
		version.format(MenuText::get(MenuText::START_VERSION, russian), NMTEG_VERSION);
		version.concat(L"\nt.me/generals_nmteg");
		writer.write(version.str(), LEFT, 197.0f, COLUMN_ART, 22.0f, 32.0f, "Segoe UI", RGB(0xC3, 0xCF, 0xDA));
		if (status != MenuText::COUNT)
			writer.write(MenuText::get(status, russian), LEFT, pageHeight * 500.0f / 1080.0f, COLUMN_ART, 34.0f, 44.0f, "Segoe UI Light", RGB(0xDF, 0xE7, 0xEE));

		// from the lower edge up
		const COLORREF gray = RGB(0xA9, 0xB8, 0xC6);
		const Bool contra = GameChoice::isContra();
		struct Paragraph { const WideChar *text; const char *font; COLORREF color; Real gap; };
		UnicodeString copyright = MenuText::get(MenuText::START_COPYRIGHT, russian);
		if (TheGameText != nullptr && !contra)
			copyright = TheGameText->fetch("GUI:EACopyright");	// the words of this language
		const Paragraph paragraphs[] =
		{
			{ MenuText::get(contra ? MenuText::START_UNOFFICIAL_CONTRA : MenuText::START_UNOFFICIAL, russian), "Segoe UI", gray, 14.0f },
			{ copyright.str(), "Segoe UI", gray, 14.0f },
			{ L"Andrey [Creator] Pestryakov\n2021 Contra Project Team", "Segoe UI", gray, 0.0f },
			{ L"Contra 009 Final, Patch 3", "Segoe UI Semibold", RGB(0xDF, 0xE7, 0xEE), 0.0f },
		};
		Real bottom = pageHeight - 50.0f;
		for (size_t i = 0; i < (contra ? ARRAY_SIZE(paragraphs) : 2); ++i)
		{
			const Paragraph &p = paragraphs[i];
			bottom -= writer.write(p.text, LEFT, 0.0f, COLUMN_ART, 18.0f, 27.0f, p.font, p.color, FALSE);
			writer.write(p.text, LEFT, bottom, COLUMN_ART, 18.0f, 27.0f, p.font, p.color);
			bottom -= p.gap;
		}
		GdiFlush();
		SelectObject(dc, old);
		DeleteDC(dc);
		return bitmap;
	}
}

HBITMAP StartScreen::createSplash(Int width, Int height)
{
	UnsignedInt *pixels = nullptr;
	return compose(width, height, MenuText::START_GAME, pixels);
}

static HWND s_cover = nullptr;
static HBITMAP s_coverPicture = nullptr;

static LRESULT CALLBACK coverProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message)
	{
		case WM_DISPLAYCHANGE:	// the old game gives the screen back
			SetWindowPos(window, HWND_TOPMOST, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), SWP_NOACTIVATE);
			InvalidateRect(window, nullptr, FALSE);
			return 0;
		case WM_ERASEBKGND:
			return TRUE;
		case WM_SETCURSOR:
			SetCursor(nullptr);
			return TRUE;
		case WM_PAINT:
		{
			PAINTSTRUCT paint;
			HDC dc = BeginPaint(window, &paint);
			RECT client;
			GetClientRect(window, &client);
			BITMAP info = {};
			GetObject(s_coverPicture, sizeof(info), &info);
			HDC source = CreateCompatibleDC(dc);
			HGDIOBJ old = SelectObject(source, s_coverPicture);
			SetStretchBltMode(dc, HALFTONE);
			StretchBlt(dc, 0, 0, client.right, client.bottom, source, 0, 0, info.bmWidth, info.bmHeight, SRCCOPY);
			SelectObject(source, old);
			DeleteDC(source);
			EndPaint(window, &paint);
			return 0;
		}
	}
	return DefWindowProcW(window, message, wParam, lParam);
}

void StartScreen::showCover(Bool show)
{
	if (show && s_cover == nullptr && !TheGlobalData->m_windowed && !TheGlobalData->m_headless)
	{
		const Int width = GetSystemMetrics(SM_CXSCREEN);
		const Int height = GetSystemMetrics(SM_CYSCREEN);
		s_coverPicture = createSplash(width, height);
		if (s_coverPicture == nullptr)
			return;
		WNDCLASSW windowClass = {};
		windowClass.lpfnWndProc = coverProc;
		windowClass.hInstance = GetModuleHandle(nullptr);
		windowClass.lpszClassName = L"NmtegCover";
		RegisterClassW(&windowClass);
		s_cover = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, windowClass.lpszClassName, L"Generals NMTEG", WS_POPUP,
			0, 0, width, height, nullptr, nullptr, windowClass.hInstance, nullptr);
		if (s_cover != nullptr)
		{
			ShowWindow(s_cover, SW_SHOWNOACTIVATE);
			UpdateWindow(s_cover);
		}
	}
	if (!show && s_cover != nullptr)
	{
		DestroyWindow(s_cover);
		s_cover = nullptr;
	}
	if (s_cover == nullptr && s_coverPicture != nullptr)
	{
		DeleteObject(s_coverPicture);
		s_coverPicture = nullptr;
	}
}

Image *W3DDisplay::createStartPicture( Bool withStatus )
{
	UnsignedInt *pixels = nullptr;
	HBITMAP bitmap = compose(getWidth(), getHeight(), withStatus ? MenuText::START_GAME : MenuText::COUNT, pixels);
	if (bitmap == nullptr)
		return nullptr;
	const size_t count = (size_t)getWidth() * getHeight();
	for (size_t i = 0; i < count; ++i)
		pixels[i] |= 0xFF000000;	// the texts of Windows have no opacity
	Image *image = createColorImage(getWidth(), getHeight(), pixels);
	DeleteObject(bitmap);
	return image;
}

void StartScreen::drawFirstFrame()
{
	Image *image = TheDisplay->createStartPicture(TRUE);
	if (image == nullptr)
		return;
	if (WW3D::Begin_Render(true, true, Vector3(0.0f, 0.0f, 0.0f)) == WW3D_ERROR_OK)
	{
		TheDisplay->drawImage(image, 0, 0, TheDisplay->getWidth(), TheDisplay->getHeight());
#if RTS_TEST_SYNC_CHECK
		const char *const test = FrameShots::getStartTest();
		if (test != nullptr && (strcmp(test, "lost") == 0 || strcmp(test, "lostold") == 0))
			DX12Device::Test_Remove_Device();	// the first Present fails
#endif
		WW3D::End_Render();
	}
	TheDisplay->freeMaskImage(image);
}
