//audio packs: the soundbanks' samples (the sound effects, the guards' shouts...) replaced
//
//a soundbank (File_COM's 2D5xxxxx: MUSX, SBNK at 0x800) has its sounds' samples in its wave data
//(SBNK +0x4C its size, +0x50 where it starts in the file) and a row of 0x24 bytes for each in its
//head, big endian, as the streams have (musx.cpp): +0 the sample's hash (2DAxxxxx), +4 samples, three
//zeros, +0x14 the loop's start in samples (-1), +0x18 rate << 16 | flags << 8 | channels (flags 0x13
//for these), +0x1C where it is in the wave data, +0x20 its size. a sample is 0x40 bytes of head, "NGCA",
//+4 the end in nibbles (14 samples a frame of 16 nibbles, + 2), +8 the start (2), +0xC the 8 predictor
//pairs, +0x2C gain, +0x2E the first frame's byte, +0x30/+0x32 the history (0), +0x34 the loop's frame
//byte and history, then DSP ADPCM frames (dsp.cpp) and 0x20 bytes more: its size is 0x60 + 8 a frame.
//every sample of the disc's is a multiple of 14 samples long
//
//a pack's file for a sample's hash is made a sample at the row's rate, as loud as the one it replaces,
//and goes where that one is, in every bank that has it: the bank keeps its size, so a longer sound is
//made at a lower rate (the row's rate is the sample's own) until it fits, and cut under 8000 Hz. a
//stereo sample (837 places on the disc) is two mono ones after the other, left and right, each with
//its head, as long as each other: its size is twice a mono one's
//
//on the disc for the banks still to load, and in memory for the loaded ones: their rows (the hash and
//the three zeros) and their samples (by the head that is there now). not while a bank that has it is
//being read
//
//which sample a voice plays: ge_voice_start has the sample's head in memory, and the first 0x2C bytes
//of a head (its length and its predictor pairs) say which of the disc's it is: a thread reads every
//bank's samples' heads once. F3 lists the samples lately played, GE_TRACESOUND logs each
#include "sound/audiopacks.h"
#include "disc.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <atomic>
#include <future>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

namespace ge::audio
{
namespace
{

const uint32_t kDspFlags = 0x13, kSampleHead = 0x40, kSampleTail = 0x20, kFrameSamples = 14, kFrameBytes = 8;
const uint32_t kMinRate = 8000;
const double kBankReading = 1.0; //seconds after a bank's last read it has been read whole

//one place of a sample: a bank's row for it and its bytes in the bank's wave data
struct Place
{
	size_t list{};
	uint32_t bank{}; //the bank's hash
	uint32_t row{}, wave{}; //their places in the .000
	std::array<uint8_t, kMusxRowSize> discRow{};
	std::vector<uint8_t> discBytes; //the sample as the disc has it, read before it's first changed
	std::array<uint8_t, 0x2C> head{}; //the head the sample has now, to find it in memory
};

struct Made { std::vector<uint8_t> bytes; uint32_t samples{}, rate{}, loop{}; };

struct Sample
{
	uint32_t hash{};
	std::vector<Place> places;
	std::vector<int> sounds; //by pack
	int shown{ -1 }, making{ -2 }, failed{ -2 };
	std::future<std::shared_ptr<Made>> made;
};

std::vector<std::unique_ptr<Sample>> g_samples;
std::map<int, int> g_counts; //by pack, the samples it has a place for

const uint32_t kHeadKey = 0x2C, kPlayableAdpcm = 3;
std::unordered_map<uint64_t, uint32_t> g_heads; //a head's first bytes -> the sample's hash, every bank's
std::atomic<bool> g_headsReady{ false };
std::mutex g_playedLock;
std::unordered_map<uint64_t, uint32_t> g_madeHeads; //the heads of the samples made, the same
std::vector<std::pair<uint32_t, Clock::time_point>> g_played; //the samples voices started lately
PPCFunc orig_voice_start = nullptr;

uint64_t HeadKey(const uint8_t* head)
{
	uint64_t h = 1469598103934665603ull;
	for (uint32_t i = 0; i < kHeadKey; ++i) h = (h ^ head[i]) * 1099511628211ull;
	return h;
}

void ReadHeads()
{
	std::unordered_map<uint64_t, uint32_t> heads;
	ForEachBank([&](const Bank& bank)
	{
		uint64_t data = 0;
		if (!disc_file(g_lists[bank.list].data.c_str(), &data, nullptr)) return;
		for (uint32_t at = kHead; at + kMusxRowSize <= bank.waves; at += 4)
		{
			const uint8_t* row = &bank.head[at];
			if ((Be32(row) & kHashKind) != kSampleHashes || Be32(row + 8) || Be32(row + 0xC) || Be32(row + 0x10) || (Be32(row + 0x18) >> 8 & 0xFF) != kDspFlags) continue;
			uint8_t head[kHeadKey];
			disc_read(data + bank.place + bank.waves + Be32(row + 0x1C), head, sizeof head);
			if (!std::memcmp(head, "NGCA", 4)) heads.emplace(HeadKey(head), Be32(row));
		}
	});
	g_heads = std::move(heads);
	g_headsReady = true;
	if (g_trace) rt_log("goldeneye: audio packs: %zu samples' heads known", g_heads.size());
}

//(voice, playable): the sample an ADPCM voice starts on
void VoiceStart(PPCContext& c)
{
	const uint32_t playable = c.r[4];
	if (guest_ptr(playable) && ld32(playable + 4) == kPlayableAdpcm && ld32(playable + 0x14))
	{
		const uint32_t head = ld32(playable + 8) + ld32(playable + 0x18) * (ld32(playable + 0xC) / ld32(playable + 0x14));
		if (guest_ptr(head) && guest_ptr(head + kHeadKey))
		{
			const uint64_t key = HeadKey(PPC_MEM(head));
			uint32_t hash = 0;
			{
				std::lock_guard<std::mutex> lock(g_playedLock);
				const auto made = g_madeHeads.find(key);
				if (made != g_madeHeads.end()) hash = made->second;
			}
			if (!hash && g_headsReady)
			{
				const auto it = g_heads.find(key);
				if (it != g_heads.end()) hash = it->second;
			}
			if (hash)
			{
				const auto now = Clock::now();
				std::lock_guard<std::mutex> lock(g_playedLock);
				g_played.erase(std::remove_if(g_played.begin(), g_played.end(), [&](const auto& p) { return p.first == hash || now - p.second > std::chrono::seconds(5); }), g_played.end());
				g_played.push_back({ hash, now });
				if (g_trace) rt_log("sound: sample %08X starts, frame %u", hash, ld32(kFrameCount));
			}
		}
	}
	orig_voice_start(c);
}

uint32_t RowSamples(const uint8_t* row) { return Be32(row + 4); }
uint32_t RowRate(const uint8_t* row) { return Be32(row + 0x18) >> 16; }
uint32_t RowSize(const uint8_t* row) { return Be32(row + 0x20); }
uint32_t RowLoop(const uint8_t* row) { return Be32(row + 0x14); }
int RowChannels(const uint8_t* row) { return (int)(Be32(row + 0x18) & 0xFF); }

std::vector<uint8_t> DiscRead(const Place& place, uint32_t at, uint32_t size)
{
	uint64_t data = 0;
	std::vector<uint8_t> out(size);
	if (disc_file(g_lists[place.list].data.c_str(), &data, nullptr)) disc_read(data + at, out.data(), out.size());
	return out;
}

double Rms(const std::vector<float>& x)
{
	double sum = 0.0;
	size_t n = 0;
	const size_t window = 800;
	std::vector<double> power;
	for (size_t at = 0; at < x.size(); at += window)
	{
		double p = 0.0;
		const size_t end = std::min(x.size(), at + window);
		for (size_t i = at; i < end; ++i) p += (double)x[i] * x[i];
		power.push_back(p / (end - at));
	}
	if (power.empty()) return 0.0;
	const double floor = *std::max_element(power.begin(), power.end()) * 1e-4;
	for (double p : power)
		if (p >= floor) { sum += p; ++n; }
	return n ? std::sqrt(sum / n) : 0.0;
}

//a pack's file as the sample at the first place (every place of a hash is the same sample), on a thread of its own
//a channel's block: the original's head with the new length, predictor pairs and contexts, its frames, the tail
std::vector<uint8_t> Block(const uint8_t* originalHead, const std::vector<int16_t>& samples, size_t loop, bool looped)
{
	int16_t coefs[16];
	DspContext start, loopContext;
	dsp_coefs(samples.data(), samples.size(), coefs);
	const std::vector<uint8_t> dsp = dsp_encode(samples.data(), samples.size(), coefs, loop, start, loopContext);
	std::vector<uint8_t> out(originalHead, originalHead + kSampleHead);
	uint8_t* head = out.data();
	PutBe32(head + 4, (uint32_t)(dsp.size() / kFrameBytes * 16 + 2));
	for (int i = 0; i < 16; ++i) { head[0xC + i * 2] = uint8_t(coefs[i] >> 8); head[0xD + i * 2] = uint8_t(coefs[i]); }
	head[0x2C] = head[0x2D] = 0;
	head[0x2E] = 0; head[0x2F] = start.predScale;
	std::memset(head + 0x30, 0, 4);
	head[0x34] = 0; head[0x35] = looped ? loopContext.predScale : 0;
	head[0x36] = uint8_t(loopContext.yn1 >> 8); head[0x37] = uint8_t(loopContext.yn1);
	head[0x38] = uint8_t(loopContext.yn2 >> 8); head[0x39] = uint8_t(loopContext.yn2);
	if (!looped) std::memset(head + 0x36, 0, 4);
	out.insert(out.end(), dsp.begin(), dsp.end());
	out.resize(out.size() + kSampleTail, 0);
	return out;
}

//the original's samples, every channel's block decoded, -1 to 1 a frame after the other
std::vector<float> Decoded(const std::vector<uint8_t>& original, uint32_t count, int channels)
{
	const size_t block = kSampleHead + (count + kFrameSamples - 1) / kFrameSamples * kFrameBytes + kSampleTail;
	std::vector<float> out((size_t)count * channels, 0.0f);
	std::vector<int16_t> pcm(count);
	for (int c = 0; c < channels; ++c)
	{
		const size_t at = c * block;
		if (original.size() < at + block - kSampleTail) break;
		int16_t coefs[16];
		for (int i = 0; i < 16; ++i) coefs[i] = (int16_t)(original[at + 0xC + i * 2] << 8 | original[at + 0xD + i * 2]);
		dsp_decode(&original[at + kSampleHead], count, coefs, pcm.data());
		for (uint32_t i = 0; i < count; ++i) out[(size_t)i * channels + c] = pcm[i] / 32768.0f;
	}
	return out;
}

//a pack's file as the sample at the first place (every place of a hash is the same sample), on a thread of
//its own. a stereo sample is two of a mono one after the other, the left and the right, each with its head
std::shared_ptr<Made> Make(const Sample& sample, const Sound& sound, const std::string& packName, std::vector<uint8_t> original)
{
	const Place& place = sample.places[0];
	const uint8_t* row = place.discRow.data();
	const uint32_t rate = RowRate(row), room = RowSize(row), count = RowSamples(row);
	const int channels = RowChannels(row);
	const bool looped = RowLoop(row) != 0xFFFFFFFFu;
	SoundFile file;
	if (sound.silent)
	{
		file.channels = channels;
		file.rate = rate;
		file.frames = count;
		file.samples.assign((size_t)count * channels, 0.0f);
	}
	else if (!sound_file_read(sound.path, file) || original.size() < kSampleHead)
	{
		rt_log("goldeneye: audio pack %s: %s can't be read, the game's own plays", packName.c_str(), sound.path.c_str());
		return nullptr;
	}
	//the sample's channels (a mono file in both, a stereo one mixed down for a mono sample), cut at its loop's end
	const size_t inFrames = file.loopEnd > 0 ? (size_t)file.loopEnd : file.frames;
	SoundFile mapped;
	mapped.channels = channels;
	mapped.rate = file.rate;
	mapped.frames = inFrames;
	mapped.samples.resize(inFrames * channels);
	for (size_t f = 0; f < inFrames; ++f)
	{
		const float* in = &file.samples[f * file.channels];
		if (channels == 1)
		{
			float sum = 0.0f;
			for (int c = 0; c < file.channels; ++c) sum += in[c];
			mapped.samples[f] = sum / file.channels;
		}
		else
			for (int c = 0; c < channels; ++c) mapped.samples[f * channels + c] = in[c % file.channels];
	}
	file.samples.clear();
	//the rate it fits its room at, a channel's half of it for a stereo one
	const uint32_t most = (room / channels - kSampleHead - kSampleTail) / kFrameBytes * kFrameSamples;
	uint32_t useRate = rate;
	size_t frames = (size_t)((double)inFrames * useRate / file.rate);
	if (frames > most)
	{
		useRate = std::max<uint32_t>(kMinRate, (uint32_t)((double)rate * most / frames));
		frames = std::min<size_t>(most, (size_t)((double)inFrames * useRate / file.rate));
	}
	std::vector<float> pcm = musx_resample(mapped, useRate, frames);
	if (rt_deterministic() && useRate == rate) //as long as the game's, a TAS's timing stays
	{
		frames = std::min<size_t>(count, most);
		pcm.resize(frames * channels, 0.0f);
	}
	//as loud as the game's own
	float gain = sound.volume;
	const double level = Rms(Decoded(original, count, channels)), own = Rms(pcm);
	if (sound.matchLevel && level > 0.0 && own > 0.0) gain *= (float)(level / own);
	float peak = 0.0f;
	for (float v : pcm) peak = std::max(peak, std::fabs(v));
	if (peak * gain > 0.99f) gain = 0.99f / peak;
	const size_t padded = (frames + kFrameSamples - 1) / kFrameSamples * kFrameSamples;
	//the loop: where the file says, else from the start, on a frame
	size_t loop = 0;
	if (looped && file.loopStart > 0) loop = std::min(padded - kFrameSamples, (size_t)((double)file.loopStart * useRate / file.rate) / kFrameSamples * kFrameSamples);
	auto made = std::make_shared<Made>();
	const size_t originalBlock = original.size() / channels;
	for (int c = 0; c < channels; ++c)
	{
		std::vector<int16_t> samples(padded, 0);
		for (size_t i = 0; i < frames; ++i) samples[i] = (int16_t)std::lround(std::clamp(pcm[i * channels + c] * gain, -1.0f, 1.0f) * 32767.0f);
		const std::vector<uint8_t> block = Block(&original[std::min(originalBlock * c, original.size() - kSampleHead)], samples, loop, looped);
		made->bytes.insert(made->bytes.end(), block.begin(), block.end());
	}
	made->samples = (uint32_t)padded;
	made->rate = useRate;
	made->loop = looped ? (uint32_t)loop : 0xFFFFFFFFu;
	if (const char* dump = std::getenv("GE_AUDIOPACKS_DUMP"))
	{
		char name[16];
		std::snprintf(name, sizeof name, "%08X.dsp", sample.hash);
		std::ofstream((std::filesystem::path(dump) / name).string(), std::ios::binary).write((const char*)made->bytes.data(), (std::streamsize)made->bytes.size());
	}
	rt_log("goldeneye: audio pack %s: sample %08X is %s (%.2f s at %u Hz%s%s, %zu place(s))", packName.c_str(), sample.hash,
		sound.silent ? "silence" : std::filesystem::path(sound.path).filename().string().c_str(), (double)frames / useRate, useRate,
		channels == 2 ? ", stereo" : "", useRate < rate ? ", lower than the game's to fit" : frames * file.rate < (double)inFrames * useRate - 1 ? ", cut to fit" : "", sample.places.size());
	return made;
}

void Write(const Place& place, uint32_t at, const std::vector<uint8_t>& bytes)
{
	auto data = std::make_shared<std::vector<uint8_t>>(bytes);
	if (!disc_rewrite(g_lists[place.list].data.c_str(), at, (uint32_t)bytes.size(), { DiscPart{ {}, 0, 0, data } }))
		rt_log("goldeneye: audio packs: a soundbank's sample couldn't be changed");
}

//what a loaded bank of a place's gets: its row (found by the hash, the three zeros and the flags) and
//its sample (found by the head it has now)
struct Change
{
	uint32_t hash{}, flagsChannels{};
	std::array<uint8_t, kMusxRowSize> row{};
	std::array<uint8_t, kHeadKey> oldHead{};
	std::vector<uint8_t> bytes;
};

//one pass over MEM1 and MEM2 for every change of a frame
void PatchMemory(const std::vector<Change>& changes)
{
	const uint32_t kMagic = 0x4E474341; //"NGCA"
	std::unordered_map<uint32_t, std::vector<const Change*>> byHash;
	std::unordered_map<uint64_t, const Change*> byHead;
	for (const Change& change : changes)
	{
		byHash[change.hash].push_back(&change);
		byHead[HeadKey(change.oldHead.data())] = &change;
	}
	const uint32_t areas[][2] = { { 0x80000000u, 0x01800000u }, { 0x90000000u, g_mem2_size } };
	const auto start = Clock::now();
	size_t rows = 0, samples = 0;
	for (const auto& area : areas)
		for (uint32_t at = 0; at + 0x40 <= area[1]; at += 4)
		{
			const uint32_t a = area[0] + at, word = ld32r(a);
			if (word == kMagic)
			{
				const auto it = byHead.find(HeadKey(PPC_MEM(a)));
				if (it == byHead.end() || at + it->second->bytes.size() > area[1]) continue;
				std::memcpy(PPC_MEM(a), it->second->bytes.data(), it->second->bytes.size());
				at += (uint32_t)it->second->bytes.size() / 4 * 4 - 4;
				++samples;
				continue;
			}
			if ((word & kHashKind) != kSampleHashes) continue;
			const auto it = byHash.find(word);
			if (it == byHash.end() || ld32r(a + 8) || ld32r(a + 0xC) || ld32r(a + 0x10)) continue;
			//every place of a hash gets the same length, loop, rate and size. +0x1C is the sample's
			//address once the bank is loaded: it stays
			const Change* pChange = it->second[0];
			if ((ld32r(a + 0x18) & 0xFFFF) != pChange->flagsChannels) continue;
			for (uint32_t k : { 0x4u, 0x14u, 0x18u, 0x20u }) st32(a + k, Be32(pChange->row.data() + k));
			++rows;
		}
	if (g_trace) rt_log("goldeneye: audio packs: %zu sample(s) changed: %zu loaded row(s), %zu loaded sample(s), in %.1f ms", changes.size(), rows, samples, std::chrono::duration<double, std::milli>(Clock::now() - start).count());
}

//a place gets bytes (a pack's sample, or the disc's: made null) on the disc, and a change for the loaded banks
void Put(Sample& sample, Place& place, const std::shared_ptr<Made>& made, std::vector<Change>& changes)
{
	const uint32_t room = RowSize(place.discRow.data());
	if (place.discBytes.empty()) place.discBytes = DiscRead(place, place.wave, room);
	std::array<uint8_t, kMusxRowSize> row = place.discRow;
	std::vector<uint8_t> bytes = place.discBytes;
	if (made)
	{
		PutBe32(row.data() + 4, made->samples);
		PutBe32(row.data() + 0x14, made->loop);
		PutBe32(row.data() + 0x18, made->rate << 16 | (Be32(row.data() + 0x18) & 0xFFFF));
		PutBe32(row.data() + 0x20, (uint32_t)made->bytes.size());
		bytes = made->bytes;
		bytes.resize(room, 0);
	}
	Write(place, place.wave, bytes);
	Write(place, place.row, std::vector<uint8_t>(row.begin(), row.end()));
	if (made)
	{
		std::lock_guard<std::mutex> lock(g_playedLock);
		g_madeHeads[HeadKey(bytes.data())] = sample.hash;
	}
	if (g_started)
	{
		Change change;
		change.hash = sample.hash;
		change.flagsChannels = Be32(place.discRow.data() + 0x18) & 0xFFFF;
		change.row = row;
		std::copy(place.head.begin(), place.head.begin() + kHeadKey, change.oldHead.begin());
		change.bytes = bytes;
		changes.push_back(std::move(change));
	}
	std::copy(bytes.begin(), bytes.begin() + place.head.size(), place.head.begin());
}

bool BankReading(const Sample& sample)
{
	for (const Place& place : sample.places)
		if (SinceRead(place.bank) < kBankReading) return true;
	return false;
}

void Update(bool wait)
{
	std::vector<Change> changes;
	if (wait) //every one started first, so they're made side by side
	{
		Update(false);
		for (auto& pSample : g_samples)
			if (pSample->making >= 0) pSample->made.wait();
	}
	for (auto& pSample : g_samples)
	{
		Sample& sample = *pSample;
		int want = Wanted(sample.sounds);
		if (want >= 0 && want == sample.failed) want = -1;
		if (sample.making >= 0 && sample.making != want)
		{
			sample.made.wait();
			sample.making = -2;
		}
		if (want == sample.shown) continue;
		if (want >= 0 && sample.making == -2)
		{
			sample.making = want;
			Place& first = sample.places[0];
			if (first.discBytes.empty()) first.discBytes = DiscRead(first, first.wave, RowSize(first.discRow.data()));
			const Sample* pMade = &sample;
			const Sound sound = g_packs[want].sounds[sample.sounds[want]];
			const std::string name = g_packs[want].name;
			std::vector<uint8_t> original = first.discBytes;
			sample.made = std::async(std::launch::async, [pMade, sound, name, original] { return Make(*pMade, sound, name, original); });
		}
		if (!wait && BankReading(sample)) continue;
		std::shared_ptr<Made> made;
		if (want >= 0)
		{
			if (!wait && sample.made.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
			made = sample.made.get();
			sample.making = -2;
			if (!made) sample.failed = want;
		}
		for (Place& place : sample.places) Put(sample, place, made, changes);
		sample.shown = made ? want : -1;
	}
	if (!changes.empty()) PatchMemory(changes);
}

} //namespace

void install_samples_trace()
{
	orig_voice_start = ppc_hook("ge_voice_start", VoiceStart);
	if (!orig_voice_start) return;
	std::thread(ReadHeads).detach();
}

std::vector<uint32_t> samples_playing()
{
	std::vector<uint32_t> out;
	const auto now = Clock::now();
	std::lock_guard<std::mutex> lock(g_playedLock);
	for (const auto& [hash, when] : g_played)
		if (now - when < std::chrono::seconds(3)) out.push_back(hash);
	return out;
}

void install_samples()
{
	std::map<uint32_t, size_t> byHash;
	for (size_t p = 0; p < g_packs.size(); ++p)
		for (size_t s = 0; s < g_packs[p].sounds.size(); ++s)
		{
			const uint32_t hash = g_packs[p].sounds[s].hash;
			if ((hash & kHashKind) != kSampleHashes) continue;
			auto it = byHash.find(hash);
			if (it == byHash.end())
			{
				it = byHash.emplace(hash, g_samples.size()).first;
				auto sample = std::make_unique<Sample>();
				sample->hash = hash;
				sample->sounds.assign(g_packs.size(), -1);
				g_samples.push_back(std::move(sample));
			}
			g_samples[it->second]->sounds[p] = (int)s;
		}
	if (g_samples.empty()) return;
	std::set<uint32_t> leftOut;
	ForEachBank([&](const Bank& bank)
	{
		for (uint32_t at = kHead; at + kMusxRowSize <= bank.waves; at += 4)
		{
			const auto it = byHash.find(Be32(&bank.head[at]));
			if (it == byHash.end()) continue;
			const uint8_t* row = &bank.head[at];
			if (Be32(row + 8) || Be32(row + 0xC) || Be32(row + 0x10) || (Be32(row + 0x18) >> 8 & 0xFF) != kDspFlags) continue;
			Sample& sample = *g_samples[it->second];
			const int channels = RowChannels(row);
			if (channels != 1 && channels != 2) { leftOut.insert(sample.hash); continue; }
			const uint32_t size = RowSize(row), offset = Be32(row + 0x1C);
			if (size / channels < kSampleHead + kSampleTail + kFrameBytes || RowSamples(row) % kFrameSamples || size % channels) { leftOut.insert(sample.hash); continue; }
			Place place;
			place.list = bank.list;
			place.bank = bank.hash;
			place.row = bank.place + at;
			place.wave = bank.place + bank.waves + offset;
			std::copy(row, row + kMusxRowSize, place.discRow.begin());
			const std::vector<uint8_t> head = DiscRead(place, place.wave, (uint32_t)place.head.size());
			if (std::memcmp(head.data(), "NGCA", 4)) { leftOut.insert(sample.hash); continue; }
			std::copy(head.begin(), head.end(), place.head.begin());
			sample.places.push_back(place);
		}
	});
	for (const auto& pSample : g_samples)
	{
		if (pSample->places.empty())
		{
			rt_log("goldeneye: audio packs: no soundbank has a sample %08X%s, its file is left out", pSample->hash, leftOut.count(pSample->hash) ? " of a kind that can be replaced" : "");
			continue;
		}
		for (size_t p = 0; p < g_packs.size(); ++p) g_counts[(int)p] += pSample->sounds[p] >= 0;
	}
	g_samples.erase(std::remove_if(g_samples.begin(), g_samples.end(), [](const std::unique_ptr<Sample>& s) { return s->places.empty(); }), g_samples.end());
	Update(true);
}

void samples_frame()
{
	if (!g_samples.empty()) Update(false);
}

int samples_of(int pack)
{
	const auto it = g_counts.find(pack);
	return it == g_counts.end() ? 0 : it->second;
}

void samples_changed()
{
	for (auto& pSample : g_samples) pSample->failed = -2;
}

} //namespace ge::audio
