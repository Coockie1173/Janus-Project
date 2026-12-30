//the maps of Find Game (Modded): the active ones of github.com/Coockie1173/GEWII-Mods, downloaded into
//onlinemaps/ (a folder a map) when that item is picked, the same a console gets on its SD card
//
//the release "maps" there has list.txt, a line a map: "NAME.zip size sha256", # in front for one that's
//off. every active one has to be here before a game: a map's folder has ready.txt with its zip's sum,
//written last, and another sum in the list gets the map again. maps that aren't active stay where they
//are and don't count
//
//everyone with the same list finds each other: a network game's version (0x4F, the game's own, in any
//other) is 20000000 | the sum over the maps of FNV-1a over the zip's sum in hex and the map's name. the
//console's code makes the same number, so neither changes alone
//
//GE_ONLINE_MAPS=DIR that folder in place of onlinemaps
#include "ge.h"
#include "../../launcher/update.h"
#include <openssl/evp.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

namespace ge
{
namespace
{

const char* const kFrom = "https://github.com/Coockie1173/GEWII-Mods/releases/download/maps/";
const size_t kMostList = 64 << 10, kMostMaps = 64, kNameLength = 43, kSumLength = 64; //the console's limits
const uint64_t kBiggest = 32 << 20;
const uint32_t kFnvStart = 0x811C9DC5, kFnvPrime = 0x01000193, kVersions = 0x20000000;
const char* const kReady = "ready.txt";

struct Map { std::string name, sum; uint64_t size{}; };

std::atomic<OnlineMaps> g_state{OnlineMaps::kIdle};
std::mutex g_lock;
std::string g_says;
std::vector<std::string> g_folders;
uint32_t g_version = 0;

void Say(const std::string& text)
{
	std::lock_guard<std::mutex> hold(g_lock);
	g_says = text;
}

std::filesystem::path Folder()
{
	const char* env = std::getenv("GE_ONLINE_MAPS");
	return env ? std::filesystem::path(env) : std::filesystem::path(GE_ROOT) / "onlinemaps";
}

bool Only(const std::string& text, const char* letters) { return !text.empty() && text.find_first_not_of(letters) == std::string::npos; }

//false for anything that isn't a list: a cut or wrong page must not turn into "no maps"
bool ReadList(const std::string& text, std::vector<Map>& maps)
{
	std::istringstream in(text);
	std::string line;
	bool any = false;
	while (std::getline(in, line))
	{
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (line.empty()) continue;
		const bool off = line[0] == '#';
		std::istringstream words(off ? line.substr(1) : line);
		std::string file, size, sum, more;
		words >> file >> size >> sum;
		if (words >> more || file.size() < 5 || file.compare(file.size() - 4, 4, ".zip") != 0) return false;
		file.resize(file.size() - 4);
		if (file.size() > kNameLength || !Only(file, "abcdefghijklmnopqrstuvwxyz0123456789_-.") || file[0] == '.' || file.back() == '.' || file.find("..") != std::string::npos) return false;
		if (size.size() > 9 || !Only(size, "0123456789") || sum.size() != kSumLength || !Only(sum, "0123456789abcdef")) return false;
		any = true;
		if (off) continue;
		maps.push_back({ file, sum, std::strtoull(size.c_str(), nullptr, 10) });
		if (maps.back().size > kBiggest || maps.size() > kMostMaps) return false;
	}
	return any;
}

std::string Sum(const std::string& bytes)
{
	unsigned char sum[EVP_MAX_MD_SIZE];
	unsigned int size = 0;
	std::string hex;
	if (!EVP_Digest(bytes.data(), bytes.size(), sum, &size, EVP_sha256(), nullptr)) return hex;
	for (unsigned int i = 0; i < size; ++i) { hex += "0123456789abcdef"[sum[i] >> 4]; hex += "0123456789abcdef"[sum[i] & 15]; }
	return hex;
}

bool Get(const std::string& file, uint64_t most, std::string& out, std::string& error)
{
	return launcher::Download(kFrom + file, [&](const char* p, size_t n) { out.append(p, n); return out.size() <= most; }, error);
}

bool Ready(const std::filesystem::path& folder, const Map& map)
{
	std::ifstream file(folder / map.name / kReady);
	std::string sum;
	return std::getline(file, sum) && sum == map.sum;
}

//downloaded, checked and unpacked next to its place, then moved there: a stop leaves nothing half
bool Install(const std::filesystem::path& folder, const Map& map, const std::string& which, std::string& error)
{
	const std::string shown = mod_shown_name("mt_" + map.name + ".edb");
	Say("Getting " + shown + which);
	std::string zip;
	if (!Get(map.name + ".zip", map.size, zip, error)) return false;
	if (zip.size() != map.size || Sum(zip) != map.sum) { error = "it isn't the file of the list"; return false; }
	Say("Unpacking " + shown + which);
	const std::filesystem::path file = folder / ".get.zip", fresh = folder / (".new-" + map.name), to = folder / map.name;
	std::error_code problem;
	std::ofstream write(file, std::ios::binary);
	write.write(zip.data(), (std::streamsize)zip.size());
	write.close();
	bool ok = write && unzip_folder(file.string(), fresh.string());
	std::filesystem::remove(file, problem);
	if (ok)
	{
		std::ofstream ready(fresh / kReady);
		ready << map.sum;
		ready.close();
		std::filesystem::remove_all(to, problem);
		std::filesystem::rename(fresh, to, problem);
		ok = ready && !problem;
	}
	if (!ok) { error = "it couldn't be saved"; std::filesystem::remove_all(fresh, problem); }
	return ok;
}

bool Update()
{
	const std::filesystem::path folder = Folder();
	std::string text, error;
	std::vector<Map> maps;
	Say("Looking for maps");
	if (!Get("list.txt", kMostList, text, error) || !ReadList(text, maps) || maps.empty())
	{
		rt_log("goldeneye: online maps: no list of maps: %s", error.empty() ? "it isn't one" : error.c_str());
		Say("Couldn't get the list of maps");
		return false;
	}
	std::error_code problem;
	std::filesystem::create_directories(folder, problem);
	int got = 0;
	uint32_t version = 0;
	std::vector<std::string> folders;
	for (size_t i = 0; i < maps.size(); ++i)
	{
		const Map& map = maps[i];
		if (!Ready(folder, map))
		{
			if (!Install(folder, map, " (" + std::to_string(i + 1) + " of " + std::to_string(maps.size()) + ")", error))
			{
				rt_log("goldeneye: online maps: %s: %s", map.name.c_str(), error.c_str());
				Say("A map couldn't be downloaded");
				return false;
			}
			++got;
		}
		uint32_t sum = kFnvStart;
		for (const char letter : map.sum + map.name) sum = (sum ^ (uint8_t)letter) * kFnvPrime;
		version += sum;
		folders.push_back((folder / map.name).string());
	}
	version = kVersions | (version & (kVersions - 1));
	rt_log("goldeneye: online maps: %zu active, %d of them new, version %08X", maps.size(), got, version);
	std::lock_guard<std::mutex> hold(g_lock);
	g_folders = folders;
	g_version = version;
	return true;
}

} //namespace

void online_maps_get()
{
	OnlineMaps was = g_state;
	if (was != OnlineMaps::kIdle && was != OnlineMaps::kFailed) return;
	g_state = OnlineMaps::kBusy;
	Say("Looking for maps");
	std::thread([] { g_state = Update() ? OnlineMaps::kHere : OnlineMaps::kFailed; }).detach();
}

OnlineMaps online_maps_state() { return g_state; }

void online_maps_served(bool ok)
{
	Say(ok ? "Choose Game Mode" : "No room for the maps");
	g_state = ok ? OnlineMaps::kReady : OnlineMaps::kNoRoom;
}

std::string online_maps_says()
{
	std::lock_guard<std::mutex> hold(g_lock);
	return g_says;
}

std::vector<std::string> online_maps_folders()
{
	std::lock_guard<std::mutex> hold(g_lock);
	return g_folders;
}

uint32_t online_maps_version()
{
	std::lock_guard<std::mutex> hold(g_lock);
	return g_version;
}

} //namespace ge
