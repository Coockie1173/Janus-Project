//the game's lists of files: Filelist.bin for the levels, File_COM.bin and a language's (File_USA.bin...) for the sound
//
//a list (version 7): a row for each file with the size of the part that stays loaded (an .edb's
//header +0x18), its hash (+4), version (+8), flags (+0xC) and where it starts in the list's .000
//file (and which .00N), then the names, scrambled by row and place
//
//the game reads each list once (the file system 806EC2D0: +8 how many lists, +0xC the lists; a
//list +0 its path, +0x24 how many files, +0x28 the files, 0x40 each by hash: +4 the size that
//stays loaded, +8 where it starts and which .00N, four times, +0x28 the file object once it has
//been asked for, +0x2C the list, +0x30 the hash, +0x34 the flags with the top bit the game's, +0x38 the version,
//+0x3C how many places). a file object keeps a copy of the places (its +0xC: +4 each 0xC bytes)
//and the size (+0x30)
#include "ge.h"
#include <algorithm>
#include <cstring>

namespace ge
{
namespace
{

const uint32_t kListVersion = 7;
const uint32_t kNameKey = 0x16; //a name's byte is its letter - 0x16 + its row + its place

const uint32_t kFileSystem = 0x806EC2D0, kSystemCount = 0x8, kSystemLists = 0xC;
const uint32_t kListPath = 0x0, kListRoom = 0x1C, kListFileCount = 0x24, kListFiles = 0x28, kEntrySize = 0x40;
const uint32_t kEntryName = 0x0, kEntryLoaded = 0x4, kEntryPlaces = 0x8, kEntryFile = 0x28, kEntryList = 0x2C, kEntryHash = 0x30, kEntryFlags = 0x34, kEntryVersion = 0x38, kEntryPlaceCount = 0x3C;
const uint32_t kPlaceSize = 0x8, kPlaceCount = 4, kFlagGame = 0x80000000;
const uint32_t kFileInfo = 0xC, kFileLoaded = 0x14, kInfoPlaces = 0x4, kInfoPlaceSize = 0xC, kInfoSize = 0x30;

uint32_t Be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
void Put32(std::vector<uint8_t>& out, uint32_t v)
{
	out.push_back(uint8_t(v >> 24)); out.push_back(uint8_t(v >> 16)); out.push_back(uint8_t(v >> 8)); out.push_back(uint8_t(v));
}

} //namespace

bool file_list_read(const std::vector<uint8_t>& bin, FileList& list)
{
	list.rows.clear();
	if (bin.size() < 0x14 || Be32(&bin[0]) != kListVersion) return false;
	const uint32_t count = Be32(&bin[8]);
	list.buildType = uint16_t(bin[12] << 8 | bin[13]);
	list.lists = uint16_t(bin[14] << 8 | bin[15]);
	const size_t names = 0x10 + Be32(&bin[0x10]);
	size_t at = 0x14;
	for (uint32_t i = 0; i < count; ++i)
	{
		if (at + 20 > bin.size()) return false;
		ListRow row{ Be32(&bin[at]), Be32(&bin[at + 4]), Be32(&bin[at + 8]), Be32(&bin[at + 12]), {}, {} };
		const uint32_t places = Be32(&bin[at + 16]);
		at += 20;
		if (at + places * 8ull > bin.size()) return false;
		for (uint32_t p = 0; p < places; ++p, at += 8) row.places.push_back({ Be32(&bin[at]), Be32(&bin[at + 4]) });
		const size_t entry = names + i * 4ull;
		if (entry + 4 > bin.size()) return false;
		for (size_t c = entry + Be32(&bin[entry]), n = 0; c < bin.size(); ++c, ++n)
		{
			const uint8_t letter = uint8_t(bin[c] + kNameKey - i - n);
			if (!letter) break;
			row.name.push_back(char(letter));
		}
		list.rows.push_back(row);
	}
	return true;
}

std::shared_ptr<std::vector<uint8_t>> file_list_write(const FileList& list)
{
	const std::vector<ListRow>& rows = list.rows;
	auto out = std::make_shared<std::vector<uint8_t>>();
	Put32(*out, kListVersion); Put32(*out, 0); Put32(*out, uint32_t(rows.size()));
	out->push_back(uint8_t(list.buildType >> 8)); out->push_back(uint8_t(list.buildType));
	out->push_back(uint8_t(list.lists >> 8)); out->push_back(uint8_t(list.lists));
	Put32(*out, 0);
	for (const ListRow& row : rows)
	{
		Put32(*out, row.size); Put32(*out, row.hash); Put32(*out, row.version); Put32(*out, row.flags);
		Put32(*out, uint32_t(row.places.size()));
		for (const auto& place : row.places) { Put32(*out, place.first); Put32(*out, place.second); }
	}
	const size_t names = out->size();
	size_t text = names + rows.size() * 4;
	for (size_t i = 0; i < rows.size(); ++i)
	{
		Put32(*out, uint32_t(text - (names + i * 4)));
		text += rows[i].name.size() + 1;
	}
	for (size_t i = 0; i < rows.size(); ++i)
		for (size_t n = 0; n <= rows[i].name.size(); ++n) //the 0 at the end is scrambled too
			out->push_back(uint8_t((n < rows[i].name.size() ? rows[i].name[n] : 0) - kNameKey + i + n));
	while (out->size() % 32) out->push_back(0);
	const uint32_t size = uint32_t(out->size()), namesAt = uint32_t(names - 0x10);
	for (int b = 0; b < 4; ++b)
	{
		(*out)[4 + b] = uint8_t(size >> (24 - b * 8));
		(*out)[0x10 + b] = uint8_t(namesAt >> (24 - b * 8));
	}
	return out;
}

uint32_t game_file_list(const char* file)
{
	const uint32_t system = ld32(kFileSystem);
	if (!guest_ptr(system)) return 0;
	std::string want = file;
	std::transform(want.begin(), want.end(), want.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
	const uint32_t count = ld32(system + kSystemCount), lists = ld32(system + kSystemLists);
	for (uint32_t i = 0; guest_ptr(lists) && i < count && i < 16; ++i)
	{
		const uint32_t list = ld32(lists + i * 4), path = guest_ptr(list) ? ld32(list + kListPath) : 0;
		if (!guest_ptr(path)) continue;
		std::string name = (const char*)PPC_MEM(path);
		std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
		if (name.size() >= want.size() && name.compare(name.size() - want.size(), std::string::npos, want) == 0) return list;
	}
	return 0;
}

//the rows are sorted by hash, so new ones need a new array. their names go behind it
uint32_t game_file_list_bytes(uint32_t list, const std::vector<ListRow>& more)
{
	size_t bytes = (ld32(list + kListFileCount) + more.size()) * kEntrySize;
	for (const ListRow& row : more) bytes += row.name.size() + 1;
	return uint32_t(bytes);
}

void game_file_list_add(uint32_t list, std::vector<ListRow> more, uint32_t block)
{
	std::sort(more.begin(), more.end(), [](const ListRow& a, const ListRow& b) { return a.hash < b.hash; });
	const uint32_t count = ld32(list + kListFileCount), files = ld32(list + kListFiles), all = count + uint32_t(more.size());
	uint32_t name = block + all * kEntrySize, from = 0;
	size_t next = 0;
	for (uint32_t i = 0; i < all; ++i)
	{
		const uint32_t to = block + i * kEntrySize, old = files + from * kEntrySize;
		if (next == more.size() || (from < count && ld32(old + kEntryHash) < more[next].hash))
		{
			for (uint32_t k = 0; k < kEntrySize; k += 4) st32(to + k, ld32(old + k));
			++from;
			continue;
		}
		const ListRow& row = more[next++];
		for (uint32_t k = 0; k < kEntrySize; k += 4) st32(to + k, 0);
		st32(to + kEntryName, name);
		for (size_t k = 0; k <= row.name.size(); ++k) st8(name++, k < row.name.size() ? (uint8_t)row.name[k] : 0);
		st32(to + kEntryLoaded, row.size);
		for (uint32_t k = 0; k < kPlaceCount; ++k) { st32(to + kEntryPlaces + k * kPlaceSize, row.places[0].first); st32(to + kEntryPlaces + k * kPlaceSize + 4, row.places[0].second); }
		st32(to + kEntryList, list);
		st32(to + kEntryHash, row.hash);
		st32(to + kEntryFlags, row.flags | kFlagGame);
		st32(to + kEntryVersion, row.version);
		st32(to + kEntryPlaceCount, 1);
	}
	st32(list + kListRoom, all);
	st32(list + kListFiles, block);
	st32(list + kListFileCount, all);
}

int game_file_list_set(uint32_t list, const ListRow& row)
{
	const uint32_t count = ld32(list + kListFileCount), files = ld32(list + kListFiles);
	uint32_t entry = 0;
	for (uint32_t i = 0; guest_ptr(files) && i < count && i < 65536 && !entry; ++i)
		if (ld32(files + i * kEntrySize + kEntryHash) == row.hash) entry = files + i * kEntrySize;
	if (!entry || row.places.empty()) return -1;
	const uint32_t place = row.places[0].first, which = row.places[0].second;
	st32(entry + kEntryLoaded, row.size);
	for (uint32_t k = 0; k < kPlaceCount; ++k) { st32(entry + kEntryPlaces + k * kPlaceSize, place); st32(entry + kEntryPlaces + k * kPlaceSize + 4, which); }
	st32(entry + kEntryPlaceCount, 1);
	st32(entry + kEntryFlags, row.flags | (ld32(entry + kEntryFlags) & kFlagGame));
	st32(entry + kEntryVersion, row.version);
	const uint32_t file = ld32(entry + kEntryFile), info = guest_ptr(file) ? ld32(file + kFileInfo) : 0;
	if (!guest_ptr(info)) return 0;
	for (uint32_t k = 0; k < kPlaceCount; ++k) st32(info + kInfoPlaces + k * kInfoPlaceSize, place);
	st32(info + kInfoSize, row.size);
	return ld32(file + kFileLoaded) ? 1 : 0;
}

} //namespace ge
