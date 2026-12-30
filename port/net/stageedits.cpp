//stage edits: the server's small changes to the disc's level files (spawns, triggers, baked light)
//
//net.cpp asks for the file after the live patch, "StageEditsUS0R.bin" and more pieces of 16 KB when it
//is longer. it is made by the server's tools/make_stage_edit.py and build_stage_edits.py: a header of six
//words (GESE, 1, the revision, the size packed, the size unpacked, the crc of what's unpacked), then an
//LZ4 block of entries, one for a level file (its hash) and a section of it (0 the part that stays
//loaded, the others streamed in play), each with its edits:
//  1 offset, length, the bytes    2 to, from, length    3 offset, colours, red, green, blue (0x100 is 1)
//
//they go in when the file or the section has been read and the game hasn't linked it up yet
//(ge_geofile_loaded, ge_geosection_loaded): its pointers are still offsets, nothing has looked at it. a
//level that is loaded again is read from the disc again, so it is edited each time
//an entry has the crc of the disc's bytes it touches: any other file is left as it is. modded games have
//their own files, the edits are for the others
//
//GE_STAGE_EDITS=FILE that file in place of the server's, and in any game (tests)
#include "ge.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace ge
{
namespace
{

const uint32_t kMark = 0x47455345, kFormat = 1; //"GESE"
const uint32_t kHeaderSize = 24, kEntryWords = 5;
const uint32_t kMostPacked = 0x10000, kMostUnpacked = 0x20000;
enum Kind : uint32_t { kSet = 1, kCopy = 2, kTint = 3 };

//a file or section object: its info at +0xC (the memory at +0x3C, the size at +0x30), at +0x20 the file's
//hash or the section's number, a section's file object at +0x24
const uint32_t kInfo = 0xC, kInfoSize = 0x30, kInfoMemory = 0x3C, kFileHash = 0x20, kSectionFile = 0x24;

std::vector<uint32_t> g_body; //the unpacked words, empty without edits
bool g_test = false; //they're GE_STAGE_EDITS'
PPCFunc orig_file_loaded = nullptr;
PPCFunc orig_section_loaded = nullptr;

uint32_t Be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

uint32_t CrcAdd(uint32_t crc, uint8_t byte)
{
	crc ^= byte;
	for (int bit = 0; bit < 8; ++bit) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
	return crc;
}

//an LZ4 block that gives exactly out's size
bool Unpack(const uint8_t* in, size_t size, std::vector<uint8_t>& out)
{
	const size_t whole = out.size();
	size_t at = 0, to = 0;
	const auto length = [&](size_t& n)
	{
		if (n != 15) return true;
		for (;;)
		{
			if (at >= size) return false;
			const uint8_t more = in[at++];
			n += more;
			if (more != 255) return true;
		}
	};
	while (at < size)
	{
		const uint8_t token = in[at++];
		size_t literals = token >> 4;
		if (!length(literals) || literals > size - at || literals > whole - to) return false;
		for (size_t i = 0; i < literals; ++i) out[to++] = in[at++];
		if (at == size) return to == whole;
		if (size - at < 2) return false;
		const size_t back = in[at] | in[at + 1] << 8;
		at += 2;
		size_t match = token & 15;
		if (!length(match)) return false;
		match += 4;
		if (back == 0 || back > to || match > whole - to) return false;
		for (size_t i = 0; i < match; ++i, ++to) out[to] = out[to - back];
	}
	return false;
}

//how many words an edit is, 0 for one that isn't right
size_t EditWords(const uint32_t* e, size_t left)
{
	if (left < 4) return 0;
	size_t words = 0;
	if (e[0] == kSet) words = e[2] & 3 ? 0 : 3 + (size_t)e[2] / 4;
	else if (e[0] == kCopy) words = 4;
	else if (e[0] == kTint) words = 6;
	return words <= left ? words : 0;
}

//every entry's sizes add up, so what goes through them later needn't ask
bool Sound(const std::vector<uint32_t>& body)
{
	if (body.empty()) return false;
	size_t at = 1;
	for (uint32_t n = 0; n < body[0]; ++n)
	{
		if (body.size() - at < kEntryWords) return false;
		const uint32_t bytes = body[at + 2];
		if (bytes & 3 || bytes / 4 < kEntryWords || bytes / 4 > body.size() - at) return false;
		const size_t end = at + bytes / 4;
		size_t p = at + kEntryWords;
		for (uint32_t i = 0; i < body[at + 4]; ++i)
		{
			const size_t words = EditWords(&body[p], end - p);
			if (words == 0) return false;
			p += words;
		}
		if (p != end) return false;
		at = end;
	}
	return at == body.size();
}

struct Range { uint32_t from, size; };

//what an edit writes, and what it reads (size 0 for none)
void Touches(const uint32_t* e, Range& writes, Range& reads)
{
	reads = { 0, 0 };
	if (e[0] == kTint) writes = { e[1], e[2] > 0x3FFFFFFF ? ~0u : e[2] * 4 };
	else if (e[0] == kSet) writes = { e[1], e[2] };
	else
	{
		writes = { e[1], e[3] };
		reads = { e[2], e[3] };
	}
}

void ApplyEdit(uint32_t memory, const uint32_t* e)
{
	if (e[0] == kSet)
	{
		for (uint32_t i = 0; i < e[2]; i += 4) st32(memory + e[1] + i, e[3 + i / 4]);
	}
	else if (e[0] == kCopy)
	{
		std::vector<uint32_t> words(e[3] / 4);
		for (size_t i = 0; i < words.size(); ++i) words[i] = ld32(memory + e[2] + uint32_t(i) * 4);
		for (size_t i = 0; i < words.size(); ++i) st32(memory + e[1] + uint32_t(i) * 4, words[i]);
	}
	else
	{
		for (uint32_t i = 0; i < e[2] * 4; i += 4)
			for (uint32_t k = 0; k < 3; ++k)
			{
				const uint32_t at = memory + e[1] + i + k;
				st8(at, (uint8_t)std::min(255u, ld8(at) * e[3 + k] >> 8));
			}
	}
}

//a file or a section of it has just been read
void Edit(uint32_t object, uint32_t file, uint32_t section)
{
	if (g_body.empty() || !(g_test || (network_game() && !modded_lobby()))) return;
	const uint32_t info = ld32(object + kInfo);
	if (!guest_ptr(info)) return;
	const uint32_t memory = ld32(info + kInfoMemory), size = ld32(info + kInfoSize);
	if (!guest_ptr(memory) || size == 0 || !guest_ptr(memory + size - 1)) return;
	size_t at = 1;
	for (uint32_t n = 0; n < g_body[0]; ++n, at += g_body[at + 2] / 4)
	{
		if (g_body[at] != file || g_body[at + 1] != section) continue;
		const uint32_t count = g_body[at + 4];
		uint32_t crc = ~0u;
		size_t p = at + kEntryWords;
		for (uint32_t i = 0; i < count; ++i, p += EditWords(&g_body[p], g_body.size() - p))
		{
			Range ranges[2];
			Touches(&g_body[p], ranges[0], ranges[1]);
			for (const Range& r : ranges)
			{
				if (r.from & 3 || r.size & 3 || r.from > size || r.size > size - r.from)
				{
					rt_log("goldeneye: stage edit of %08X section %u is outside the file (%X, %X bytes of %X): left out", file, section, r.from, r.size, size);
					return;
				}
				for (uint32_t k = 0; k < r.size; ++k) crc = CrcAdd(crc, ld8(memory + r.from + k));
			}
		}
		if (~crc != g_body[at + 3])
		{
			rt_log("goldeneye: stage edit of %08X section %u is for another file (%08X, not %08X): left out", file, section, ~crc, g_body[at + 3]);
			return;
		}
		p = at + kEntryWords;
		for (uint32_t i = 0; i < count; ++i, p += EditWords(&g_body[p], g_body.size() - p)) ApplyEdit(memory, &g_body[p]);
		rt_log("goldeneye: stage edit of %08X section %u: %u edits", file, section, count);
		return;
	}
}

//(the file)
void FileLoaded(PPCContext& c)
{
	const uint32_t object = c.r[3];
	if (guest_ptr(object)) Edit(object, ld32(object + kFileHash), 0);
	orig_file_loaded(c);
}

//(the section)
void SectionLoaded(PPCContext& c)
{
	const uint32_t object = c.r[3];
	const uint32_t file = guest_ptr(object) ? ld32(object + kSectionFile) : 0;
	if (guest_ptr(file)) Edit(object, ld32(file + kFileHash), ld32(object + kFileHash));
	orig_section_loaded(c);
}

bool Take(const std::vector<uint8_t>& file, const char*& why)
{
	g_body.clear();
	why = "it's not a stage edits file we know";
	if (file.size() < kHeaderSize || Be32(&file[0]) != kMark || Be32(&file[4]) != kFormat) return false;
	const uint32_t packed = Be32(&file[12]), size = Be32(&file[16]);
	why = "its sizes are wrong";
	if (packed > file.size() - kHeaderSize || size == 0 || size > kMostUnpacked || size & 3) return false;
	std::vector<uint8_t> bytes(size);
	why = "it's damaged";
	if (!Unpack(&file[kHeaderSize], packed, bytes)) return false;
	uint32_t crc = ~0u;
	for (uint8_t b : bytes) crc = CrcAdd(crc, b);
	if (~crc != Be32(&file[20])) return false;
	std::vector<uint32_t> body(size / 4);
	for (size_t i = 0; i < body.size(); ++i) body[i] = Be32(&bytes[i * 4]);
	if (!Sound(body)) return false;
	g_body.swap(body);
	rt_log("goldeneye: stage edits, revision %u: %u level files or sections", Be32(&file[8]), g_body[0]);
	return true;
}

} //namespace

uint32_t stage_edits_size(const std::vector<uint8_t>& first)
{
	if (first.size() < kHeaderSize || Be32(&first[0]) != kMark) return 0;
	const uint32_t packed = Be32(&first[12]);
	return packed > kMostPacked - kHeaderSize ? 0 : kHeaderSize + packed;
}

void stage_edits_take(const std::vector<uint8_t>& file)
{
	if (g_test) return;
	const char* why = nullptr;
	if (!Take(file, why)) rt_log("goldeneye: the server's stage edits are left out, %s", why);
}

void stage_edits_forget()
{
	if (!g_test) g_body.clear();
}

void install_stage_edits()
{
	orig_file_loaded = ppc_hook("ge_geofile_loaded", FileLoaded);
	orig_section_loaded = ppc_hook("ge_geosection_loaded", SectionLoaded);
	if (!orig_file_loaded || !orig_section_loaded) rt_die("goldeneye: the level files' loading is not hooked in this build");
	const char* path = std::getenv("GE_STAGE_EDITS");
	if (!path) return;
	std::vector<uint8_t> file;
	if (FILE* f = std::fopen(path, "rb"))
	{
		file.resize(kMostPacked);
		file.resize(std::fread(file.data(), 1, file.size(), f));
		std::fclose(f);
	}
	const char* why = nullptr;
	g_test = Take(file, why);
	if (!g_test) rt_log("goldeneye: GE_STAGE_EDITS %s is left out, %s", path, why);
}

} //namespace ge
