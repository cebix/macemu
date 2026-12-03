/*
 *  clip_windows.cpp - Clipboard handling, Windows implementation
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "sysdeps.h"

#include <limits.h>
#include <vector>

#include "macos_util.h"
#include "clip.h"
#include "prefs.h"
#include "cpu_emulation.h"
#include "main.h"
#include "emul_op.h"

#define DEBUG 0
#include "debug.h"

#ifndef NO_STD_NAMESPACE
using std::vector;
#endif


// Script Manager constants
enum {
	smRoman            = 0,
	smJapanese         = 1,
	smTradChinese      = 2,
	smKorean           = 3,
	smArabic           = 4,
	smHebrew           = 5,
	smGreek            = 6,
	smCyrillic         = 7,
	smSimpChinese      = 25,
	smCentralEuroRoman = 29,
	smMacSysScript     = 18
};

// Conversion tables (fallback when Windows Mac code pages are unavailable)
static const uint8 mac2iso[0x80] = {
	0xc4, 0xc5, 0xc7, 0xc9, 0xd1, 0xd6, 0xdc, 0xe1,
	0xe0, 0xe2, 0xe4, 0xe3, 0xe5, 0xe7, 0xe9, 0xe8,
	0xea, 0xeb, 0xed, 0xec, 0xee, 0xef, 0xf1, 0xf3,
	0xf2, 0xf4, 0xf6, 0xf5, 0xfa, 0xf9, 0xfb, 0xfc,
	0x2b, 0xb0, 0xa2, 0xa3, 0xa7, 0xb7, 0xb6, 0xdf,
	0xae, 0xa9, 0x20, 0xb4, 0xa8, 0x23, 0xc6, 0xd8,
	0x20, 0xb1, 0x3c, 0x3e, 0xa5, 0xb5, 0xf0, 0x53,
	0x50, 0x70, 0x2f, 0xaa, 0xba, 0x4f, 0xe6, 0xf8,
	0xbf, 0xa1, 0xac, 0x2f, 0x66, 0x7e, 0x44, 0xab,
	0xbb, 0x2e, 0x20, 0xc0, 0xc3, 0xd5, 0x4f, 0x6f,
	0x2d, 0x2d, 0x22, 0x22, 0x60, 0x27, 0xf7, 0x20,
	0xff, 0x59, 0x2f, 0xa4, 0x3c, 0x3e, 0x66, 0x66,
	0x23, 0xb7, 0x2c, 0x22, 0x25, 0xc2, 0xca, 0xc1,
	0xcb, 0xc8, 0xcd, 0xce, 0xcf, 0xcc, 0xd3, 0xd4,
	0x20, 0xd2, 0xda, 0xdb, 0xd9, 0x69, 0x5e, 0x7e,
	0xaf, 0x20, 0xb7, 0xb0, 0xb8, 0x22, 0xb8, 0x20
};

static const uint8 iso2mac[0x80] = {
	0xad, 0xb0, 0xe2, 0xc4, 0xe3, 0xc9, 0xa0, 0xe0,
	0xf6, 0xe4, 0xde, 0xdc, 0xce, 0xb2, 0xb3, 0xb6,
	0xb7, 0xd4, 0xd5, 0xd2, 0xd3, 0xa5, 0xd0, 0xd1,
	0xf7, 0xaa, 0xdf, 0xdd, 0xcf, 0xba, 0xfd, 0xd9,
	0xca, 0xc1, 0xa2, 0xa3, 0xdb, 0xb4, 0xbd, 0xa4,
	0xac, 0xa9, 0xbb, 0xc7, 0xc2, 0xf0, 0xa8, 0xf8,
	0xa1, 0xb1, 0xc3, 0xc5, 0xab, 0xb5, 0xa6, 0xe1,
	0xfc, 0xc6, 0xbc, 0xc8, 0xf9, 0xda, 0xd7, 0xc0,
	0xcb, 0xe7, 0xe5, 0xcc, 0x80, 0x81, 0xae, 0x82,
	0xe9, 0x83, 0xe6, 0xe8, 0xed, 0xea, 0xeb, 0xec,
	0xf5, 0x84, 0xf1, 0xee, 0xef, 0xcd, 0x85, 0xfb,
	0xaf, 0xf4, 0xf2, 0xf3, 0x86, 0xfa, 0xb8, 0xa7,
	0x88, 0x87, 0x89, 0x8b, 0x8a, 0x8c, 0xbe, 0x8d,
	0x8f, 0x8e, 0x90, 0x91, 0x93, 0x92, 0x94, 0x95,
	0xfe, 0x96, 0x98, 0x97, 0x99, 0x9b, 0x9a, 0xd6,
	0xbf, 0x9d, 0x9c, 0x9e, 0x9f, 0xff, 0xb9, 0xd8
};

// Flag: Don't convert clipboard text
static bool no_clip_conversion;

// Flag for PutScrap(): the data was put by GetScrap(), don't bounce it back to the Windows side
static bool we_put_this_data = false;

// Track Windows clipboard sequence number so GetScrap() does not bounce Mac data back
static bool have_clip_seq = false;
static DWORD last_clip_seq = 0;

// Define a byte array (rewrite if it's a bottleneck)
struct ByteArray : public vector<uint8> {
	uint8 *data() { return &(*this)[0]; }
};

// Prototypes
static void do_putscrap(uint32 type, void *scrap, int32 length);
static void do_getscrap(void **handle, uint32 type, int32 offset);

// From main_windows.cpp
extern HWND GetMainWindowHandle(void);


/*
 *  Record the current Windows clipboard sequence number
 */

static void update_clip_seq(DWORD seq)
{
	if (seq != 0) {
		last_clip_seq = seq;
		have_clip_seq = true;
	}
}


/*
 *  Get Mac OS Script Manager variable (e.g. system script)
 */

static int GetMacScriptManagerVariable(uint16 varID)
{
	M68kRegisters r = {};

	// Verify _ScriptUtil ($A8B5) is implemented before calling it
	r.d[0] = 0xa8b5;
	Execute68kTrap(0xa746, &r);				// NGetTrapAddress(_ScriptUtil, ToolTrap)
	uint32 script_util_addr = r.a[0];
	r.d[0] = 0xa89f;
	Execute68kTrap(0xa746, &r);				// NGetTrapAddress(_Unimplemented, ToolTrap)
	if (script_util_addr == 0 || script_util_addr == r.a[0])
		return -1;

	int ret = -1;
	static const uint8 proc[] = {
		0x59, 0x8f,							// subq.l	#4,sp
		0x3f, 0x00,							// move.w	d0,-(sp)
		0x2f, 0x3c, 0x84, 0x02, 0x00, 0x08,	// move.l	#$84020008,-(sp)
		0xa8, 0xb5,							// ScriptUtil()
		0x20, 0x1f,							// move.l	(sp)+,d0
		uint8(M68K_RTS >> 8), uint8(M68K_RTS)
	};
	r.d[0] = sizeof(proc);
	Execute68kTrap(0xa71e, &r);				// NewPtrSysClear()
	uint32 proc_area = r.a[0];
	if (proc_area) {
		Host2Mac_memcpy(proc_area, proc, sizeof(proc));
		r.d[0] = varID;
		Execute68k(proc_area, &r);
		ret = (int)r.d[0];
		r.a[0] = proc_area;
		Execute68kTrap(0xa01f, &r);			// DisposePtr()
	}
	return ret;
}


/*
 *  Map Mac OS system script to Windows code page (0 if unavailable)
 */

static UINT GetMacTextCodePage(void)
{
	int script = GetMacScriptManagerVariable(smMacSysScript);
	UINT cp = 10000;	// x-mac-roman
	UINT fallback_cp = 0;
	switch (script) {
	case smRoman:            cp = 10000; break;
	case smJapanese:         cp = 10001; fallback_cp = 932; break;
	case smTradChinese:      cp = 10002; fallback_cp = 950; break;
	case smKorean:           cp = 10003; fallback_cp = 949; break;
	case smArabic:           cp = 10004; break;
	case smHebrew:           cp = 10005; break;
	case smGreek:            cp = 10006; break;
	case smCyrillic:         cp = 10007; break;
	case smSimpChinese:      cp = 10008; fallback_cp = 936; break;
	case smCentralEuroRoman: cp = 10029; break;
	default:                 cp = 10000; break;
	}
	if (IsValidCodePage(cp))
		return cp;
	if (fallback_cp != 0 && IsValidCodePage(fallback_cp))
		return fallback_cp;
	return 0;
}


/*
 *  Initialization
 */

void ClipInit(void)
{
	no_clip_conversion = PrefsFindBool("noclipconversion");
	have_clip_seq = false;
	last_clip_seq = 0;
}


/*
 *  Deinitialization
 */

void ClipExit(void)
{
}


/*
 *  Mac application wrote to clipboard
 */

void PutScrap(uint32 type, void *scrap, int32 length)
{
	D(bug("PutScrap type %08lx, data %p, length %ld\n", type, scrap, length));
	if (we_put_this_data) {
		we_put_this_data = false;
		return;
	}
	if (length <= 0) {
		update_clip_seq(GetClipboardSequenceNumber());
		return;
	}

	do_putscrap(type, scrap, length);
}

static void do_putscrap(uint32 type, void *scrap, int32 length)
{
	if (type != FOURCC('T','E','X','T')) {	// 'TEXT' only
		// Mac clipboard was updated with non-TEXT data (e.g. PICT); don't let
		// stale Windows text overwrite it on the next GetScrap('TEXT').
		update_clip_seq(GetClipboardSequenceNumber());
		return;
	}

	D(bug(" clipping TEXT\n"));

	ByteArray clip_data;
	vector<wchar_t> wclip_data;
	UINT uFormat = 0;
	const void *out_ptr = NULL;
	size_t out_bytes = 0;

	if (!no_clip_conversion) {
		UINT cp = GetMacTextCodePage();
		if (cp != 0) {
			int wlen = MultiByteToWideChar(cp, 0, (const char *)scrap, length, NULL, 0);
			if (wlen > 0) {
				vector<wchar_t> wtmp(wlen);
				int written = MultiByteToWideChar(cp, 0, (const char *)scrap, length, &wtmp[0], wlen);
				if (written > 0) {
					wclip_data.reserve((size_t)written + 16);
					for (int i = 0; i < written; i++) {
						wchar_t wc = wtmp[i];
						wclip_data.push_back(wc);
						if (wc == L'\r' && (i + 1 >= written || wtmp[i + 1] != L'\n'))	// CR -> CR/LF
							wclip_data.push_back(L'\n');
					}
					wclip_data.push_back(L'\0');
					uFormat = CF_UNICODETEXT;
					out_ptr = &wclip_data[0];
					out_bytes = wclip_data.size() * sizeof(wchar_t);
				}
			}
		}
	}

	if (uFormat == 0) {
		// Raw passthrough (noclipconversion) or fallback MacRoman -> ISO-Latin1
		const uint8 *p = (const uint8 *)scrap;
		for (int32 i = 0; i < length; i++) {
			uint8 c = p[i];
			if (c < 0x80) {
				if (c == 13 && (i + 1 >= length || p[i + 1] != 10)) {	// CR -> CR/LF
					clip_data.push_back(13);
					c = 10;
				}
			} else if (!no_clip_conversion)
				c = mac2iso[c & 0x7f];
			clip_data.push_back(c);
		}
		clip_data.push_back(0);
		uFormat = CF_TEXT;
		out_ptr = clip_data.data();
		out_bytes = clip_data.size();
	}

	// Transfer data to the native clipboard
	HWND hMainWindow = GetMainWindowHandle();
	if (!hMainWindow || !OpenClipboard(hMainWindow)) {
		update_clip_seq(GetClipboardSequenceNumber());
		return;
	}
	EmptyClipboard();
	HANDLE hData = GlobalAlloc(GMEM_MOVEABLE, out_bytes);
	if (hData) {
		void *data = GlobalLock(hData);
		if (data) {
			memcpy(data, out_ptr, out_bytes);
			GlobalUnlock(hData);
			if (!SetClipboardData(uFormat, hData))
				GlobalFree(hData);
		} else {
			GlobalFree(hData);
		}
	}
	CloseClipboard();
	update_clip_seq(GetClipboardSequenceNumber());
}

/*
 * Mac application zeroes clipboard
 */

void ZeroScrap()
{

}

/*
 *  Mac application reads clipboard
 */

void GetScrap(void **handle, uint32 type, int32 offset)
{
	D(bug("GetScrap handle %p, type %08x, offset %d\n", handle, type, offset));

	do_getscrap(handle, type, offset);
}

static void do_getscrap(void **handle, uint32 type, int32 offset)
{
	if (type != FOURCC('T','E','X','T'))	// 'TEXT' only
		return;

	// Only import from Windows if the host clipboard changed since our last sync
	DWORD seq = GetClipboardSequenceNumber();
	if (seq != 0 && have_clip_seq && seq == last_clip_seq)
		return;

	UINT cp = !no_clip_conversion ? GetMacTextCodePage() : 0;

	// Get the native clipboard data
	HWND hMainWindow = GetMainWindowHandle();
	if (!hMainWindow || !OpenClipboard(hMainWindow))
		return;

	ByteArray mac_text;
	bool got_data = false;

	if (cp != 0) {
		HANDLE hData = GetClipboardData(CF_UNICODETEXT);
		if (hData) {
			const wchar_t *wdata = (const wchar_t *)GlobalLock(hData);
			if (wdata) {
				D(bug(" clipping UNICODETEXT\n"));
				size_t max_chars = GlobalSize(hData) / sizeof(wchar_t);
				vector<wchar_t> wnorm;
				wnorm.reserve(max_chars);
				for (size_t i = 0; i < max_chars; i++) {
					wchar_t wc = wdata[i];
					if (wc == L'\0')
						break;
					if (wc == L'\r' && i + 1 < max_chars && wdata[i + 1] == L'\n') {
						wnorm.push_back(L'\r');
						i++;
					} else if (wc == L'\n') {
						wnorm.push_back(L'\r');
					} else {
						wnorm.push_back(wc);
					}
				}
				if (wnorm.empty()) {
					got_data = true;
				} else if (wnorm.size() <= (size_t)INT_MAX) {
					int mlen = WideCharToMultiByte(cp, 0, &wnorm[0], (int)wnorm.size(), NULL, 0, NULL, NULL);
					if (mlen > 0) {
						mac_text.resize(mlen);
						int written = WideCharToMultiByte(cp, 0, &wnorm[0], (int)wnorm.size(), (char *)mac_text.data(), mlen, NULL, NULL);
						if (written > 0) {
							mac_text.resize(written);
							got_data = true;
						} else {
							mac_text.clear();
						}
					}
				}
				GlobalUnlock(hData);
			}
		}
	}

	if (!got_data) {
		HANDLE hData = GetClipboardData(CF_TEXT);
		if (hData) {
			const uint8 *data = (const uint8 *)GlobalLock(hData);
			if (data) {
				D(bug(" clipping TEXT\n"));
				size_t length = GlobalSize(hData);
				mac_text.reserve(length);
				for (size_t i = 0; i < length; i++) {
					uint8 c = data[i];
					if (c < 0x80) {
						if (c == 0)
							break;
						if (c == 13 && i + 1 < length && data[i + 1] == 10) {	// CR/LF -> CR
							c = 13;
							i++;
						} else if (c == 10 && !no_clip_conversion) {			// LF -> CR
							c = 13;
						}
					} else if (!no_clip_conversion)
						c = iso2mac[c & 0x7f];
					mac_text.push_back(c);
				}
				GlobalUnlock(hData);
			}
		}
	}

	seq = GetClipboardSequenceNumber();
	CloseClipboard();

	if (mac_text.empty() || mac_text.size() > (size_t)INT_MAX) {
		update_clip_seq(seq);
		return;
	}

	// Allocate space for new scrap on MacOS side
	M68kRegisters r = {};
	r.d[0] = (uint32)mac_text.size();
	Execute68kTrap(0xa71e, &r);	// NewPtrSysClear()
	uint32 scrap_area = r.a[0];

	if (scrap_area) {
		Host2Mac_memcpy(scrap_area, mac_text.data(), mac_text.size());

		// Add new data to clipboard
		static const uint8 proc[] = {
			0x59, 0x8f,					// subq.l	#4,sp
			0xa9, 0xfc,					// ZeroScrap()
			0x2f, 0x3c, 0, 0, 0, 0,		// move.l	#length,-(sp)
			0x2f, 0x3c, 0, 0, 0, 0,		// move.l	#type,-(sp)
			0x2f, 0x3c, 0, 0, 0, 0,		// move.l	#outbuf,-(sp)
			0xa9, 0xfe,					// PutScrap()
			0x58, 0x8f,					// addq.l	#4,sp
			uint8(M68K_RTS >> 8), uint8(M68K_RTS)
		};
		r.d[0] = sizeof(proc);
		Execute68kTrap(0xa71e, &r);	// NewPtrSysClear()
		uint32 proc_area = r.a[0];
		if (proc_area) {
			Host2Mac_memcpy(proc_area, proc, sizeof(proc));
			WriteMacInt32(proc_area +  6, (uint32)mac_text.size());
			WriteMacInt32(proc_area + 12, type);
			WriteMacInt32(proc_area + 18, scrap_area);
			we_put_this_data = true;
			Execute68k(proc_area, &r);
			we_put_this_data = false;
			update_clip_seq(seq);

			r.a[0] = proc_area;
			Execute68kTrap(0xa01f, &r);	// DisposePtr
		}

		// We are done with scratch memory
		r.a[0] = scrap_area;
		Execute68kTrap(0xa01f, &r);		// DisposePtr
	}
}
