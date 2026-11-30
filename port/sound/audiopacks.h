//what the audio packs' files share: the packs, the sound's file lists, the soundbanks, the game's reads
//audiopacks.cpp the packs and the streams, samples.cpp the soundbanks' samples
#pragma once
#include "ge.h"
#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ge::audio
{

const uint32_t kHead = 0x800; //a MUSX file's header, a stream's data or a bank's SBNK after it
const uint32_t kHashKind = 0xFFF00000, kStreamHashes = 0x2D400000, kBankHashes = 0x2D500000, kSoundHashes = 0x2D700000, kSampleHashes = 0x2DA00000;

using Clock = std::chrono::steady_clock;
using Bytes = std::shared_ptr<std::vector<uint8_t>>;

//a pack's file for one of the game's sounds
struct Sound
{
	std::string path;
	uint32_t hash{};
	float volume{ 1.0f };
	bool matchLevel{ true };
	bool silent{}; //silence as long as the game's sound, no file (pack.txt's HASH silent)
};

struct Pack
{
	std::string name, folder, about;
	std::vector<Sound> sounds;
	bool on{ true };
	int modpack{ -1 }; //a modpack's audio/: it plays while that modpack is installed
};

//one of the sound's lists: File_COM.bin and its .000, a language's
struct List
{
	std::string bin, data;
	FileList rows;
	uint64_t dataSize{};
	std::vector<std::pair<uint32_t, uint32_t>> starts; //every file's place and hash, by place, for the reads
};

extern std::vector<Pack> g_packs; //by name
extern std::vector<List> g_lists;
extern bool g_started; //the lists on the disc are written, the game reads them now
extern bool g_trace;

std::string Lower(std::string text);
inline uint32_t Be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
inline void PutBe32(uint8_t* p, uint32_t v) { p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v); }
//the first pack that's on and has a file of the hash, by its sound in each pack (-1 none); -1 for the disc's
int Wanted(const std::vector<int>& sounds);
//every soundbank of every list: its place in the .000 and its bytes up to its wave data (SBNK +0x50)
struct Bank { size_t list{}; uint32_t hash{}, place{}, waves{}; std::vector<uint8_t> head; };
void ForEachBank(const std::function<void(const Bank&)>& each);
double SinceRead(uint32_t hash); //seconds since the game last read a file of the hash, a lot for never

//samples.cpp
void install_samples(); //after the packs and lists, before the lists are written
void samples_frame(); //the packs that changed, on the game's thread
int samples_of(int pack); //the samples a pack replaces
void samples_changed(); //a pack was turned on or off
void install_samples_trace(); //which sample each voice starts on, whether there are packs or not
std::vector<uint32_t> samples_playing(); //the samples voices started on in the last 3 seconds

} //namespace ge::audio
