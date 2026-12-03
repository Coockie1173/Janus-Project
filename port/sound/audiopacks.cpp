//audio packs: sound files that take the place of the game's own music, ambience and speech
//
//a pack is a folder or a zip in audiopacks/ (next to modpacks/), any number of them on at once
//(Enhancements > Audio > Audio Mods). a modpack's audio/ folder is one more, that plays while the
//modpack is installed and before the others. a file in it is named for the hash of the sound it replaces,
//anywhere in its name: club_2D409E11.wav, 2D409E11.wav, music/2D409E11 the club.wav. tools/audio.py
//lists the game's sounds and exports them, to find the one. when two packs that are on have a file
//for the same sound, the first of them by name has its way
//
//the game's music, ambience and speech are streams (musx.cpp), files of their own in File_COM.000
//and the languages' File_USA.000... (File_COM.bin's rows com_str_HASH.sfx). a replaced stream gets
//a place behind the end of its .000 with room for the biggest of its files, the disc's too, and its
//row points there while a pack's file is in it (filelist.cpp), the disc's file otherwise. a pack's
//file is made a stream like the one it replaces: its channels, its rate, its loop. the game plays it
//as its own, so the music's volume, the levels' reverb, a 3D sound's place and distance are all as
//they were. its length and loop are the soundbanks' rows for it (musx.cpp): those get the new
//file's, on the disc for the banks still to load and in memory for the loaded ones
//
//in the deterministic mode (TAS) a stream keeps the game's length, cut or filled out with silence: a
//line of speech the game waits for ends when it did
//
//a pack's file is made a stream on a thread of its own, the first time it's needed, and kept in
//audiopacks/.cache by what it was made of (a month after it was last used). a stream the
//game read lately is still playing: it gets its new file once it stops
//
//the game reads a stream through its file system (ge_file_read_start, files.cpp) from +0x800 on,
//0x40000 as it starts and 0x20000 at a time after: the request has the .000's name at +8 and where
//the piece starts in it at +0x120. that says which stream it is and when it starts
//
//pack.txt in a pack, optional, lines of
//    about = what the pack is
//    volume = 0.8               every file of the pack that loud
//    2D409E11 volume 0.5        that file half as loud as it is made by default (as loud as the game's)
//    2D409E11 loudness off      that file as loud as it is, not matched to the game's
//    2D409B4C silent            silence in its place, as long as the game's sound, no file needed
//
//GE_AUDIOPACKS=DIR the packs' folder (audiopacks in the game's folder by default)
//GE_AUDIOPACKS_ON=a/b the packs that are on (the menu saves LAUNCH_AUDIOPACKSON). a pack is off until turned on,
//a modpack's own is on until turned off
//GE_TRACESOUND=1 logs every stream that starts, with its hash
//GE_AUDIOPACKS_DUMP=DIR writes every stream made to DIR/HASH.sfx (tools/audio.py decode reads one), every sample to DIR/HASH.dsp
#include "sound/audiopacks.h"
#include "disc.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

namespace ge::audio
{

std::vector<Pack> g_packs;
std::vector<List> g_lists;
bool g_started = false;
bool g_trace = std::getenv("GE_TRACESOUND") != nullptr;

namespace
{

const uint64_t kSector = 0x800;
const uint32_t kRequestFile = 0x8, kRequestPlace = 0x120, kRequestPathLength = 0x20;
const double kPlaying = 3.0; //seconds after its last read a stream is taken to have stopped, at least
const double kPiece = 0x20000; //what the file system reads of a playing stream at a time (0x40000 as it starts)
const char* const kUnzipped = ".unzipped";
const char* const kCache = ".cache"; //the streams made, by what they were made of
const auto kCacheKept = std::chrono::hours(24 * 30); //a stream not used for that long is deleted
const char* const kPackText = "pack.txt";
const char* const kModpackAudio = "audio"; //a modpack's own audio pack
//the lists of the sound: the one every language has, then the languages' (only the ones the disc has count)
const char* const kLists[] = { "File_COM", "File_USA", "File_FRE", "File_SPA", "File_ENG", "File_GER", "File_ITA", "File_DUT" };

//a replaced sound in one list: its place behind the .000 and what is in it
struct Slot
{
	size_t list{};
	uint32_t hash{};
	ListRow disc;
	MusxStream stream;
	uint64_t at{}, room{};
	std::vector<int> sounds; //by pack, its sound of the hash, -1 for none
	int shown{ -2 }; //the pack whose file is in it, -1 the disc's
	int making{ -2 }; //the pack whose file is being made for it, -2 none
	std::future<Bytes> made;
	std::shared_ptr<double> level; //the disc's stream's loudness, once it was worked out
	int failed{ -2 }; //the pack whose file couldn't be made, not tried again until the packs change
	struct BankRow { size_t list{}; uint32_t place{}; std::array<uint8_t, kMusxRowSize> disc{}; };
	std::vector<BankRow> bankRows; //the soundbanks' rows the game plays it by: their place in their .000 and the disc's bytes
};

std::vector<std::unique_ptr<Slot>> g_slots;
std::filesystem::path g_root; //the packs' folder
std::mutex g_readLock;
struct Read { Clock::time_point last; double window{}; }; //when the game last read a file, and how long a stream plays on after that at most
std::map<uint32_t, Read> g_reads; //by hash

std::string Trimmed(const std::string& text)
{
	const size_t from = text.find_first_not_of(" \t\r\n"), to = text.find_last_not_of(" \t\r\n");
	return from == std::string::npos ? std::string() : text.substr(from, to - from + 1);
}

//the last 8 hex digits in a row in a name that make a stream's, a bank sample's or a sound's hash, 0 for none
uint32_t HashIn(const std::string& name)
{
	uint32_t found = 0;
	for (size_t i = 0; i + 8 <= name.size(); ++i)
	{
		if ((i > 0 && std::isxdigit((unsigned char)name[i - 1])) || (i + 8 < name.size() && std::isxdigit((unsigned char)name[i + 8]))) continue;
		const std::string digits = name.substr(i, 8);
		if (digits.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) continue;
		const uint32_t hash = (uint32_t)std::strtoul(digits.c_str(), nullptr, 16);
		const uint32_t kind = hash & kHashKind;
		if (kind == kStreamHashes || kind == kSampleHashes || kind == kSoundHashes) found = hash;
	}
	return found;
}

void ReadPackText(Pack& pack)
{
	std::ifstream in(std::filesystem::path(pack.folder) / kPackText);
	float packVolume = 1.0f;
	for (std::string line; std::getline(in, line);)
	{
		line = Trimmed(line);
		if (line.empty() || line[0] == '#') continue;
		const size_t eq = line.find('=');
		const std::string setting = eq == std::string::npos ? std::string() : Lower(Trimmed(line.substr(0, eq)));
		if (setting == "about")
		{
			pack.about = Trimmed(line.substr(eq + 1));
			continue;
		}
		if (setting == "volume")
		{
			packVolume = std::clamp((float)std::atof(line.substr(eq + 1).c_str()), 0.0f, 8.0f);
			continue;
		}
		std::istringstream words(line);
		std::string hashText;
		words >> hashText;
		const uint32_t hash = HashIn(hashText);
		if (!hash) continue;
		auto sound = std::find_if(pack.sounds.begin(), pack.sounds.end(), [&](const Sound& s) { return s.hash == hash; });
		for (std::string key; words >> key;)
		{
			key = Lower(key);
			if (key == "silent")
			{
				if (sound == pack.sounds.end()) { pack.sounds.push_back({ {}, hash }); sound = pack.sounds.end() - 1; }
				sound->silent = true;
				continue;
			}
			std::string value;
			if (!(words >> value) || sound == pack.sounds.end()) break;
			if (key == "volume") sound->volume = std::clamp((float)std::atof(value.c_str()), 0.0f, 8.0f);
			else if (key == "loudness") sound->matchLevel = Lower(value) != "off";
		}
	}
	for (Sound& sound : pack.sounds) sound.volume *= packVolume;
}

void ReadPack(Pack& pack)
{
	std::error_code error;
	std::vector<std::filesystem::path> files;
	for (const auto& entry : std::filesystem::recursive_directory_iterator(pack.folder, error))
		if (entry.is_regular_file(error) && sound_file_kind(entry.path().string())) files.push_back(entry.path());
	std::sort(files.begin(), files.end());
	for (const auto& file : files)
	{
		const uint32_t hash = HashIn(file.stem().string());
		if (!hash) { rt_log("goldeneye: audio pack %s: %s has no sound's hash in its name, left out", pack.name.c_str(), file.filename().string().c_str()); continue; }
		if (std::any_of(pack.sounds.begin(), pack.sounds.end(), [&](const Sound& s) { return s.hash == hash; }))
		{
			rt_log("goldeneye: audio pack %s: a second file for %08X, %s is left out", pack.name.c_str(), hash, file.filename().string().c_str());
			continue;
		}
		pack.sounds.push_back({ file.string(), hash });
	}
	ReadPackText(pack);
}

//the modpacks' audio/ folders first, while their pack is installed (they belong with its levels), then
//audiopacks/ by name: a folder each, and a zip each (unzip.cpp: into .unzipped, which isn't one)
void FindPacks()
{
	std::error_code error;
	for (int modpack = 0; modpack < modpack_count(); ++modpack)
	{
		if (modpack_vanilla(modpack)) continue;
		const std::filesystem::path audio = std::filesystem::path(modpack_folder(modpack)) / kModpackAudio;
		if (!std::filesystem::is_directory(audio, error)) continue;
		Pack pack{ modpack_name(modpack) + " (modpack)", audio.string(), {}, {} };
		pack.modpack = modpack;
		g_packs.push_back(pack);
	}
	const size_t ofModpacks = g_packs.size();
	const char* env = std::getenv("GE_AUDIOPACKS");
	g_root = env ? std::filesystem::path(env) : std::filesystem::path(GE_ROOT) / "audiopacks"; //the cache's too
	std::vector<std::filesystem::path> zips;
	for (const auto& entry : std::filesystem::directory_iterator(g_root, error))
	{
		const std::string name = entry.path().filename().string();
		if (name.empty() || name[0] == '.') continue;
		if (entry.is_directory(error)) g_packs.push_back({ name, entry.path().string(), {}, {} });
		else if (Lower(entry.path().extension().string()) == ".zip") zips.push_back(entry.path());
	}
	for (const auto& zip : zips)
	{
		const std::string name = zip.stem().string();
		if (std::any_of(g_packs.begin() + ofModpacks, g_packs.end(), [&](const Pack& p) { return Lower(p.name) == Lower(name); }))
		{
			rt_log("goldeneye: audio packs: there is a folder %s, %s is left out", name.c_str(), zip.filename().string().c_str());
			continue;
		}
		const std::filesystem::path folder = g_root / kUnzipped / name;
		if (unzip_pack(zip.string(), folder.string())) g_packs.push_back({ name, folder.string(), {}, {} });
	}
	std::sort(g_packs.begin() + ofModpacks, g_packs.end(), [](const Pack& a, const Pack& b) { return Lower(a.name) < Lower(b.name); });
	for (Pack& pack : g_packs) ReadPack(pack);
	const std::string on = "/" + Lower(saved_setting("GE_AUDIOPACKS_ON", "LAUNCH_AUDIOPACKSON")) + "/";
	const std::string off = "/" + Lower(saved_setting("GE_AUDIOPACKS_OFF", "LAUNCH_AUDIOPACKSOFF")) + "/";
	for (Pack& pack : g_packs)
		pack.on = pack.modpack >= 0 ? off.find("/" + Lower(pack.name) + "/") == std::string::npos : on.find("/" + Lower(pack.name) + "/") != std::string::npos;
}


Bytes DiscBytes(const Slot& slot)
{
	uint64_t at = 0;
	auto out = std::make_shared<std::vector<uint8_t>>(slot.disc.size);
	if (slot.disc.places.empty() || !disc_file(g_lists[slot.list].data.c_str(), &at, nullptr)) return nullptr;
	disc_read(at + slot.disc.places[0].first, out->data(), out->size());
	return out;
}

//a pack's file as the slot's stream, on a thread of its own
//a made stream's name in the cache: everything it was made of (the file as it is now, the stream, the settings)
std::filesystem::path CachePath(const Slot& slot, const Sound& sound, size_t frames)
{
	std::error_code error;
	const auto size = std::filesystem::file_size(sound.path, error);
	const auto time = std::filesystem::last_write_time(sound.path, error).time_since_epoch().count();
	char key[512];
	std::snprintf(key, sizeof key, "%s|%llu|%lld|%08X|%d|%u|%u|%u|%g|%d|%zu|4", sound.path.c_str(), (unsigned long long)size, (long long)time, slot.hash,
		slot.stream.channels, slot.stream.rate, slot.stream.samples, slot.stream.loopStart, sound.volume, sound.matchLevel, frames);
	uint64_t h = 1469598103934665603ull;
	for (const char* c = key; *c; ++c) h = (h ^ (uint8_t)*c) * 1099511628211ull;
	char name[32];
	std::snprintf(name, sizeof name, "%016llX.sfx", (unsigned long long)h);
	return g_root / kCache / name;
}

//a pack's file as the slot's stream, on a thread of its own: the cache's, or made and put in the cache
Bytes Make(const Slot& slot, const Sound& sound, const std::string& packName)
{
	const auto start = Clock::now();
	const size_t frames = slot.bankRows.empty() || rt_deterministic() ? slot.stream.samples : 0;
	const std::filesystem::path cached = CachePath(slot, sound, frames);
	std::error_code error;
	if (!sound.silent)
	{
		std::ifstream in(cached, std::ios::binary);
		auto out = std::make_shared<std::vector<uint8_t>>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		MusxStream check;
		if (!out->empty() && out->size() <= slot.room && musx_read(*out, check) && check.channels == slot.stream.channels)
		{
			std::filesystem::last_write_time(cached, std::filesystem::file_time_type::clock::now(), error); //used: kept
			if (g_trace) rt_log("goldeneye: audio pack %s: %08X is %s, from the cache", packName.c_str(), slot.hash, std::filesystem::path(sound.path).filename().string().c_str());
			return out;
		}
	}
	const Bytes original = DiscBytes(slot);
	SoundFile file;
	if (sound.silent)
	{
		file.channels = slot.stream.channels;
		file.rate = slot.stream.rate;
		file.frames = slot.stream.samples;
		file.samples.assign(file.frames * file.channels, 0.0f);
	}
	else if (!original || !sound_file_read(sound.path, file))
	{
		rt_log("goldeneye: audio pack %s: %s can't be read, the game's own plays", packName.c_str(), sound.path.c_str());
		return nullptr;
	}
	double level = 0.0;
	if (sound.matchLevel && !sound.silent)
	{
		if (*slot.level < 0.0) *slot.level = musx_level(*original, slot.stream);
		level = *slot.level;
	}
	auto out = std::make_shared<std::vector<uint8_t>>(musx_make(*original, slot.stream, file, level, sound.volume, frames));
	if (out->size() > slot.room)
	{
		rt_log("goldeneye: audio pack %s: %s came out bigger than its room, the game's own plays", packName.c_str(), sound.path.c_str());
		return nullptr;
	}
	if (!sound.silent)
	{
		//written aside and moved in place: the languages' slots of a line of speech make the same file at once
		std::filesystem::create_directories(cached.parent_path(), error);
		std::filesystem::path aside = cached;
		aside += "." + std::to_string(std::hash<std::thread::id>()(std::this_thread::get_id())) + ".part";
		std::ofstream(aside, std::ios::binary).write((const char*)out->data(), (std::streamsize)out->size());
		std::filesystem::rename(aside, cached, error);
		if (error) std::filesystem::remove(aside, error);
	}
	if (const char* dump = std::getenv("GE_AUDIOPACKS_DUMP"))
	{
		char name[16];
		std::snprintf(name, sizeof name, "%08X.sfx", slot.hash);
		std::ofstream((std::filesystem::path(dump) / name).string(), std::ios::binary).write((const char*)out->data(), (std::streamsize)out->size());
	}
	rt_log("goldeneye: audio pack %s: %08X is %s (%.1f s, %d channel(s) at %u Hz, made in %.2f s)", packName.c_str(), slot.hash,
		sound.silent ? "silence" : std::filesystem::path(sound.path).filename().string().c_str(), (double)musx_frames(slot.stream, file) / slot.stream.rate, slot.stream.channels,
		slot.stream.rate, std::chrono::duration<double>(Clock::now() - start).count());
	return out;
}

//the cache's streams not used for a month
void TrimCache()
{
	std::error_code error;
	const auto now = std::filesystem::file_time_type::clock::now();
	for (const auto& entry : std::filesystem::directory_iterator(g_root / kCache, error))
		if (entry.is_regular_file(error) && (now - entry.last_write_time(error) > kCacheKept || entry.path().extension() == ".part")) std::filesystem::remove(entry.path(), error);
}

bool Playing(uint32_t hash)
{
	std::lock_guard<std::mutex> lock(g_readLock);
	const auto it = g_reads.find(hash);
	return it != g_reads.end() && Clock::now() - it->second.last < std::chrono::duration<double>(it->second.window);
}

//a loaded soundbank's row for a stream, found by the hash, the three zeros, its rate and channels
struct RowChange { uint32_t rateChannels{}; std::array<uint8_t, kMusxRowSize> row{}; };

//one pass over MEM1 and MEM2 for every stream that changed in a frame
void PatchLoadedRows(const std::map<uint32_t, RowChange>& changes)
{
	const uint32_t areas[][2] = { { 0x80000000u, 0x01800000u }, { 0x90000000u, g_mem2_size } };
	size_t patched = 0;
	for (const auto& area : areas)
		for (uint32_t at = 0; at + kMusxRowSize <= area[1]; at += 4)
		{
			const uint32_t a = area[0] + at, word = ld32r(a);
			if ((word & kHashKind) != kStreamHashes) continue;
			const auto it = changes.find(word);
			if (it == changes.end() || ld32r(a + 8) || ld32r(a + 0xC) || ld32r(a + 0x10) || (ld32r(a + 0x18) & 0xFFFF00FFu) != it->second.rateChannels) continue;
			for (uint32_t k = 4; k < kMusxRowSize; k += 4) st32(a + k, Be32(it->second.row.data() + k));
			++patched;
		}
	if (g_trace) rt_log("goldeneye: audio packs: %zu stream(s) changed, %zu loaded soundbank row(s)", changes.size(), patched);
}

//the soundbanks' rows say the stream's length and loop: on the disc for the banks to come, and a change for the loaded ones
void PutBankRows(const Slot& slot, const MusxStream& stream, std::map<uint32_t, RowChange>& changes)
{
	if (slot.bankRows.empty()) return;
	std::array<uint8_t, kMusxRowSize> row{};
	for (const Slot::BankRow& bank : slot.bankRows)
	{
		row = bank.disc;
		if (slot.shown >= 0) musx_row_set(row.data(), stream);
		auto bytes = std::make_shared<std::vector<uint8_t>>(row.begin(), row.end());
		if (!disc_rewrite(g_lists[bank.list].data.c_str(), bank.place, kMusxRowSize, { DiscPart{ {}, 0, 0, bytes } }))
			rt_log("goldeneye: audio packs: a soundbank's row for %08X couldn't be changed", slot.hash);
	}
	if (g_started) changes[slot.hash] = RowChange{ (uint32_t)slot.stream.rate << 16 | (uint32_t)slot.stream.channels, row };
}

//a pack's bytes go in the slot and its row points there, or the row goes back to the disc's file (pack -1).
//the row is the list's on the disc while the game hasn't read it, then the game's copy
void Put(Slot& slot, int pack, const Bytes& bytes, std::map<uint32_t, RowChange>& changes)
{
	ListRow row = slot.disc;
	if (pack >= 0)
	{
		if (!bytes || !disc_rewrite(g_lists[slot.list].data.c_str(), slot.at, slot.room, { DiscPart{ {}, 0, 0, bytes } }))
		{
			rt_log("goldeneye: audio packs: %08X couldn't be put in place", slot.hash);
			pack = -1;
		}
		else
		{
			row.size = (uint32_t)bytes->size();
			row.places = { { (uint32_t)slot.at, 0 } };
		}
	}
	slot.shown = pack;
	MusxStream now = slot.stream;
	if (pack >= 0) musx_read(*bytes, now);
	PutBankRows(slot, now, changes);
	if (!g_started)
	{
		for (ListRow& r : g_lists[slot.list].rows.rows)
			if (r.hash == slot.hash) r = row;
		return;
	}
	const std::string name = Lower(g_lists[slot.list].bin);
	const uint32_t list = game_file_list(name.c_str());
	if (list && game_file_list_set(list, row) > 0 && g_trace) rt_log("goldeneye: audio packs: %08X is loaded as it changes", slot.hash);
}

//every slot that should have another file: its making started, or it's put in place once made and its stream has stopped
void Update(bool wait)
{
	std::map<uint32_t, RowChange> changes;
	if (wait) //every one started first, so they're made side by side
	{
		for (auto& pSlot : g_slots)
		{
			Slot& slot = *pSlot;
			const int want = Wanted(slot.sounds);
			if (want < 0 || want == slot.shown || slot.making != -2 || want == slot.failed) continue;
			slot.making = want;
			const Slot* pSlotMade = &slot;
			const Sound sound = g_packs[want].sounds[slot.sounds[want]];
			const std::string name = g_packs[want].name;
			slot.made = std::async(std::launch::async, [pSlotMade, sound, name] { return Make(*pSlotMade, sound, name); });
		}
	}
	for (auto& pSlot : g_slots)
	{
		Slot& slot = *pSlot;
		int want = Wanted(slot.sounds);
		if (want >= 0 && want == slot.failed) want = -1;
		if (slot.making >= 0 && slot.making != want)
		{
			slot.made.wait(); //thrown away, but its thread has the slot
			slot.making = -2;
		}
		if (want == slot.shown) continue;
		if (want >= 0 && slot.making == -2)
		{
			slot.making = want;
			const Slot* pSlotMade = &slot;
			const Sound sound = g_packs[want].sounds[slot.sounds[want]];
			const std::string name = g_packs[want].name;
			slot.made = std::async(std::launch::async, [pSlotMade, sound, name] { return Make(*pSlotMade, sound, name); });
		}
		if (!wait && Playing(slot.hash)) continue;
		if (want < 0)
		{
			Put(slot, -1, nullptr, changes);
			continue;
		}
		if (!wait && slot.made.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
		const Bytes bytes = slot.made.get();
		slot.making = -2;
		Put(slot, bytes ? want : -1, bytes, changes);
		if (!bytes) slot.failed = want; //not made again until it's wanted anew
	}
	if (!changes.empty()) PatchLoadedRows(changes);
}

//the file that starts at or before place: where, and its hash
std::pair<uint32_t, uint32_t> StartAt(const List& list, uint32_t place)
{
	auto it = std::upper_bound(list.starts.begin(), list.starts.end(), std::make_pair(place, 0xFFFFFFFFu));
	if (it == list.starts.begin()) return { 0, 0 };
	return *--it;
}

//a sound (2D7xxxxx, what the game plays by name) is the samples and streams it picks from: a file of a
//pack for a sound is the file of each of them that the pack has none of its own for. a bank's sound
//table (SBNK +0x14 how many, +0x18 where, from that field) has 0x10 a sound: its hash, two offsets
//from their own fields (+4 its settings, +8 its elements) and at +0xC how many elements; an element
//is 8 bytes, the second an offset from itself to the row it plays: a sample's, a stream's or another
//sound's. every one of the disc's 35410 elements lands on a row
void ExpandSounds()
{
	bool any = false;
	for (const Pack& pack : g_packs)
		for (const Sound& sound : pack.sounds) any |= (sound.hash & kHashKind) == kSoundHashes;
	if (!any) return;
	std::map<uint32_t, std::set<uint32_t>> elements;
	ForEachBank([&](const Bank& bank)
	{
		const std::vector<uint8_t>& d = bank.head;
		const uint32_t count = Be32(&d[kHead + 0x14]), table = kHead + 0x18 + Be32(&d[kHead + 0x18]);
		for (uint32_t i = 0; i < count && table + i * 0x10 + 0x10 <= d.size(); ++i)
		{
			const uint32_t entry = table + i * 0x10, list = entry + 8 + Be32(&d[entry + 8]);
			std::set<uint32_t>& out = elements[Be32(&d[entry])];
			for (uint32_t k = 0; k < d[entry + 0xC]; ++k)
			{
				const uint32_t field = list + k * 8 + 4;
				if (field + 4 > d.size()) break;
				const uint32_t row = field + Be32(&d[field]); //negative ones wrap round to the right place
				if (row + 4 <= d.size()) out.insert(Be32(&d[row]));
			}
		}
	});
	//its streams and samples, through the sounds it plays
	std::function<void(uint32_t, std::set<uint32_t>&, int)> leaves = [&](uint32_t sound, std::set<uint32_t>& out, int depth)
	{
		const auto it = elements.find(sound);
		if (it == elements.end() || depth > 8) return;
		for (uint32_t hash : it->second)
		{
			if ((hash & kHashKind) == kSoundHashes) leaves(hash, out, depth + 1);
			else if ((hash & kHashKind) == kStreamHashes || (hash & kHashKind) == kSampleHashes) out.insert(hash);
		}
	};
	for (Pack& pack : g_packs)
	{
		std::vector<Sound> added;
		for (const Sound& sound : pack.sounds)
		{
			if ((sound.hash & kHashKind) != kSoundHashes) continue;
			std::set<uint32_t> hashes;
			leaves(sound.hash, hashes, 0);
			if (hashes.empty()) rt_log("goldeneye: audio pack %s: no soundbank has a sound %08X, %s is left out", pack.name.c_str(), sound.hash, sound.path.c_str());
			for (uint32_t hash : hashes)
			{
				if (std::any_of(pack.sounds.begin(), pack.sounds.end(), [&](const Sound& s) { return s.hash == hash; }) ||
					std::any_of(added.begin(), added.end(), [&](const Sound& s) { return s.hash == hash; })) continue;
				Sound one = sound;
				one.hash = hash;
				added.push_back(one);
			}
		}
		pack.sounds.erase(std::remove_if(pack.sounds.begin(), pack.sounds.end(), [](const Sound& s) { return (s.hash & kHashKind) == kSoundHashes; }), pack.sounds.end());
		pack.sounds.insert(pack.sounds.end(), added.begin(), added.end());
	}
}

//the lists of the sound the disc has
void ReadLists()
{
	for (const char* name : kLists)
	{
		List list;
		list.bin = std::string(name) + ".bin";
		list.data = std::string(name) + ".000";
		uint64_t at = 0, size = 0;
		if (!disc_file(list.bin.c_str(), &at, &size) || !disc_file(list.data.c_str(), nullptr, &list.dataSize)) continue;
		std::vector<uint8_t> bin(size);
		disc_read(at, bin.data(), bin.size());
		if (!file_list_read(bin, list.rows)) { rt_log("goldeneye: audio packs: %s isn't a list of files", list.bin.c_str()); continue; }
		g_lists.push_back(std::move(list));
	}
}

//the soundbanks' rows for the slots' streams. a row in a bank of the slot's own list goes with it,
//one in another list's with the slot of that hash in the first list that has it
void FindBankRows()
{
	std::map<uint32_t, std::vector<Slot*>> byHash;
	for (auto& pSlot : g_slots) byHash[pSlot->hash].push_back(pSlot.get());
	if (byHash.empty()) return;
	ForEachBank([&](const Bank& bank)
	{
		for (uint32_t at = kHead; at + kMusxRowSize <= bank.waves; at += 4)
		{
			const uint32_t hash = Be32(&bank.head[at]);
			const auto slots = byHash.find(hash);
			if (slots == byHash.end()) continue;
			Slot* pSlot = slots->second[0];
			for (Slot* pOne : slots->second)
				if (pOne->list == bank.list) pSlot = pOne;
			if (!musx_row_of(&bank.head[at], hash, pSlot->stream)) continue;
			Slot::BankRow found;
			found.list = bank.list;
			found.place = bank.place + at;
			std::copy(&bank.head[at], &bank.head[at] + kMusxRowSize, found.disc.begin());
			pSlot->bankRows.push_back(found);
		}
	});
	for (const auto& pSlot : g_slots)
		if (pSlot->bankRows.empty()) rt_log("goldeneye: audio packs: no soundbank plays %08X, its file stays as long as the game's", pSlot->hash);
}

//a slot in every list that has the hash, for each hash of every pack, behind the list's .000
void MakeSlots()
{
	std::map<std::pair<size_t, uint32_t>, size_t> slotOf;
	for (size_t p = 0; p < g_packs.size(); ++p)
	{
		Pack& pack = g_packs[p];
		for (size_t s = 0; s < pack.sounds.size(); ++s)
		{
			const Sound& sound = pack.sounds[s];
			if ((sound.hash & kHashKind) != kStreamHashes) continue; //a bank's sample (samples.cpp)
			SoundFile head;
			if (!sound.silent && !sound_file_read(sound.path, head, false))
			{
				rt_log("goldeneye: audio pack %s: %s isn't a sound file that can be read, left out", pack.name.c_str(), sound.path.c_str());
				continue;
			}
			bool found = false;
			for (size_t l = 0; l < g_lists.size(); ++l)
			{
				const auto row = std::find_if(g_lists[l].rows.rows.begin(), g_lists[l].rows.rows.end(), [&](const ListRow& r) { return r.hash == sound.hash; });
				if (row == g_lists[l].rows.rows.end() || row->places.empty()) continue;
				found = true;
				auto known = slotOf.find({ l, sound.hash });
				if (known == slotOf.end())
				{
					auto slot = std::make_unique<Slot>();
					slot->list = l;
					slot->hash = sound.hash;
					slot->disc = *row;
					slot->sounds.assign(g_packs.size(), -1);
					slot->level = std::make_shared<double>(-1.0);
					std::vector<uint8_t> first(kHead);
					uint64_t at = 0;
					disc_file(g_lists[l].data.c_str(), &at, nullptr);
					disc_read(at + row->places[0].first, first.data(), first.size());
					if (!musx_read(first, slot->stream))
					{
						rt_log("goldeneye: audio pack %s: %08X isn't a stream of the game's, %s is left out", pack.name.c_str(), sound.hash, sound.path.c_str());
						continue;
					}
					slot->room = row->size;
					known = slotOf.emplace(std::make_pair(l, sound.hash), g_slots.size()).first;
					g_slots.push_back(std::move(slot));
				}
				Slot& slot = *g_slots[known->second];
				slot.sounds[p] = (int)s;
				if (!sound.silent) slot.room = std::max<uint64_t>(slot.room, musx_size(slot.stream, head));
			}
			if (!found) rt_log("goldeneye: audio pack %s: the game has no stream %08X, %s is left out", pack.name.c_str(), sound.hash, sound.path.c_str());
		}
	}
	//each list's slots behind its .000, the list rewritten with the files there at the start
	for (size_t l = 0; l < g_lists.size(); ++l)
	{
		List& list = g_lists[l];
		std::vector<DiscPart> parts;
		DiscPart original;
		original.original = true;
		parts.push_back(original);
		uint64_t end = list.dataSize;
		bool any = false;
		for (auto& pSlot : g_slots)
		{
			if (pSlot->list != l) continue;
			const uint64_t at = (end + kSector - 1) & ~(kSector - 1);
			if (at + pSlot->room > 0xFFFFFFFFull) { rt_log("goldeneye: audio packs: no room left in %s for %08X", list.data.c_str(), pSlot->hash); continue; }
			DiscPart gap, room;
			gap.size = at - end;
			room.size = pSlot->room;
			parts.push_back(gap);
			parts.push_back(room);
			pSlot->at = at;
			end = at + pSlot->room;
			any = true;
		}
		if (!any) continue;
		if (!disc_replace(list.data.c_str(), parts))
		{
			rt_log("goldeneye: audio packs: %s couldn't be replaced", list.data.c_str());
			g_slots.erase(std::remove_if(g_slots.begin(), g_slots.end(), [&](const std::unique_ptr<Slot>& s) { return s->list == l; }), g_slots.end());
			continue;
		}
	}
	g_slots.erase(std::remove_if(g_slots.begin(), g_slots.end(), [](const std::unique_ptr<Slot>& s) { return s->at == 0; }), g_slots.end());
	FindBankRows();
}

} //namespace

std::string Lower(std::string text)
{
	std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
	return text;
}

int Wanted(const std::vector<int>& sounds)
{
	for (size_t p = 0; p < g_packs.size() && p < sounds.size(); ++p)
		if (g_packs[p].on && sounds[p] >= 0 && (g_packs[p].modpack < 0 || g_packs[p].modpack == modpack_active())) return (int)p;
	return -1;
}

void ForEachBank(const std::function<void(const Bank&)>& each)
{
	const uint32_t kBankMagic = 0x53424E4B, kWaveStart = 0x50; //"SBNK", where its wave data starts
	for (size_t l = 0; l < g_lists.size(); ++l)
	{
		uint64_t data = 0;
		if (!disc_file(g_lists[l].data.c_str(), &data, nullptr)) continue;
		for (const ListRow& row : g_lists[l].rows.rows)
		{
			if ((row.hash & kHashKind) != kBankHashes || row.places.empty() || row.size < kHead + 0x60) continue;
			Bank bank;
			bank.list = l;
			bank.hash = row.hash;
			bank.place = row.places[0].first;
			std::vector<uint8_t> first(kHead + 0x60);
			disc_read(data + bank.place, first.data(), first.size());
			if (std::memcmp(first.data(), "MUSX", 4) || Be32(&first[kHead]) != kBankMagic) continue;
			bank.waves = Be32(&first[kHead + kWaveStart]);
			if (bank.waves <= kHead || bank.waves > row.size) continue;
			bank.head.resize(bank.waves);
			disc_read(data + bank.place, bank.head.data(), bank.head.size());
			each(bank);
		}
	}
}

double SinceRead(uint32_t hash)
{
	std::lock_guard<std::mutex> lock(g_readLock);
	const auto it = g_reads.find(hash);
	return it == g_reads.end() ? 1e9 : std::chrono::duration<double>(Clock::now() - it->second.last).count();
}

} //namespace ge::audio

namespace ge
{

using namespace audio;

void install_audio_packs()
{
	ReadLists();
	FindPacks();
	ExpandSounds();
	const auto start = Clock::now();
	if (!g_packs.empty()) MakeSlots();
	if (!g_packs.empty()) install_samples();
	if (!g_packs.empty()) TrimCache();
	//the files of the packs that are on, made before the game starts (it reads the lists first thing)
	Update(true);
	for (List& list : g_lists)
	{
		if (!std::any_of(g_slots.begin(), g_slots.end(), [&](const std::unique_ptr<Slot>& s) { return &g_lists[s->list] == &list; })) continue;
		if (!disc_replace(list.bin.c_str(), { DiscPart{ {}, 0, 0, file_list_write(list.rows) } })) rt_log("goldeneye: audio packs: %s couldn't be replaced", list.bin.c_str());
	}
	g_started = true;
	install_samples_trace(); //its thread reads the banks: not before the lists' files have moved
	for (List& list : g_lists)
	{
		for (const ListRow& row : list.rows.rows)
			for (const auto& place : row.places) list.starts.push_back({ place.first, row.hash });
		for (const auto& pSlot : g_slots)
			if (&g_lists[pSlot->list] == &list) list.starts.push_back({ (uint32_t)pSlot->at, pSlot->hash });
		std::sort(list.starts.begin(), list.starts.end());
		list.starts.erase(std::unique(list.starts.begin(), list.starts.end()), list.starts.end());
	}
	if (g_packs.empty()) return;
	int on = 0;
	for (const Pack& pack : g_packs) on += pack.on;
	int samples = 0;
	for (size_t p = 0; p < g_packs.size(); ++p) samples += samples_of((int)p);
	rt_log("goldeneye: audio packs: %zu, %d on, %zu stream(s) and %d sample(s) they replace, ready in %.2f s", g_packs.size(), on, g_slots.size(), samples, std::chrono::duration<double>(Clock::now() - start).count());
}

void audio_packs_frame()
{
	if (g_packs.empty()) return;
	Update(false);
	samples_frame();
}

void audio_packs_read(uint32_t request)
{
	if (g_lists.empty() || !guest_ptr(request)) return;
	const char* path = (const char*)PPC_MEM(request + kRequestFile);
	std::string file(path, strnlen(path, kRequestPathLength));
	file = Lower(file.substr(file.find_last_of("/\\") + 1));
	for (const List& list : g_lists)
	{
		if (Lower(list.data) != file) continue;
		const uint32_t place = ld32(request + kRequestPlace);
		const auto [start, hash] = StartAt(list, place);
		if (!hash) return;
		const auto now = Clock::now();
		std::lock_guard<std::mutex> lock(g_readLock);
		Read& read = g_reads[hash];
		if (read.window == 0.0)
		{
			read.window = kPlaying;
			if ((hash & kHashKind) == kStreamHashes)
			{
				//a piece at 4 bits a sample: how long the stream plays on it
				std::vector<uint8_t> head(kHead);
				uint64_t at = 0;
				MusxStream stream;
				disc_file(list.data.c_str(), &at, nullptr);
				disc_read(at + start, head.data(), head.size());
				if (musx_read(head, stream)) read.window = std::max(kPlaying, 1.5 * kPiece / (stream.rate * stream.channels / 2.0));
			}
		}
		read.last = now;
		if ((hash & kHashKind) == kStreamHashes && place == start + kHead && g_trace) //it's read from its data on, the header is never read
		{
			const bool replaced = std::any_of(g_slots.begin(), g_slots.end(), [&](const std::unique_ptr<Slot>& s) { return s->hash == hash && s->shown >= 0; });
			rt_log("sound: stream %08X starts (%s), frame %u%s", hash, list.data.c_str(), ld32(kFrameCount), replaced ? ", an audio pack's" : "");
		}
		return;
	}
}

std::vector<uint32_t> audio_samples_playing() { return samples_playing(); }

namespace
{
std::mutex g_askedLock;
std::vector<std::pair<uint32_t, Clock::time_point>> g_asked;
}

void audio_sound_asked(uint32_t hash)
{
	if ((hash & kHashKind) != kSoundHashes) return;
	const auto now = Clock::now();
	std::lock_guard<std::mutex> lock(g_askedLock);
	g_asked.erase(std::remove_if(g_asked.begin(), g_asked.end(), [&](const auto& p) { return p.first == hash || now - p.second > std::chrono::seconds(5); }), g_asked.end());
	g_asked.push_back({ hash, now });
}

std::vector<uint32_t> audio_sounds_asked()
{
	std::vector<uint32_t> out;
	const auto now = Clock::now();
	std::lock_guard<std::mutex> lock(g_askedLock);
	for (const auto& [hash, when] : g_asked)
		if (now - when < std::chrono::seconds(3)) out.push_back(hash);
	return out;
}

std::vector<uint32_t> audio_streams_playing()
{
	std::vector<uint32_t> out;
	const auto now = Clock::now();
	std::lock_guard<std::mutex> lock(g_readLock);
	for (const auto& [hash, read] : g_reads)
		if ((hash & kHashKind) == kStreamHashes && now - read.last < std::chrono::duration<double>(read.window)) out.push_back(hash);
	return out;
}

int audio_pack_count() { return (int)g_packs.size(); }
const std::string& audio_pack_name(int pack) { static const std::string none; return pack >= 0 && pack < (int)g_packs.size() ? g_packs[pack].name : none; }
bool audio_pack_on(int pack) { return pack >= 0 && pack < (int)g_packs.size() && g_packs[pack].on; }
void set_audio_pack_on(int pack, bool on)
{
	if (pack < 0 || pack >= (int)g_packs.size()) return;
	g_packs[pack].on = on;
	for (auto& pSlot : g_slots) pSlot->failed = -2;
	samples_changed();
}

std::string audio_pack_about(int pack)
{
	if (pack < 0 || pack >= (int)g_packs.size()) return {};
	const Pack& p = g_packs[pack];
	int sounds = 0, before = 0;
	std::set<uint32_t> counted;
	for (const auto& pSlot : g_slots)
	{
		if (pSlot->sounds[pack] < 0 || !counted.insert(pSlot->hash).second) continue;
		++sounds;
		for (int other = 0; other < pack; ++other)
			if (g_packs[other].on && pSlot->sounds[other] >= 0) { ++before; break; }
	}
	std::string about = p.about.empty() ? std::string() : p.about + " ";
	if (p.modpack >= 0) about += "Plays while the modpack " + modpack_name(p.modpack) + " is installed. ";
	sounds += samples_of(pack);
	about += "Replaces " + std::to_string(sounds) + " of the game's sounds.";
	if (before) about += " " + std::to_string(before) + " of them a pack before it by name has too, and plays.";
	return about;
}

std::string audio_packs_saved(bool on)
{
	std::string list;
	for (const Pack& pack : g_packs)
		if ((pack.modpack < 0) == on && pack.on == on) list += (list.empty() ? "" : "/") + pack.name;
	return list;
}

} //namespace ge
