//the game's sound streams: read one, and make one out of a sound file in its place
//
//a stream is a MUSX file (version 10, WII_) of 0x800 bytes of header and the data after it. its
//details are at 0x40 (DAT8), little endian: +0x04 the data's size, +0x08 channels, +0x0C rate,
//+0x10 codec (1 IMA ADPCM, every stream of the disc), +0x14 2 played once, 3 looped, +0x18 the
//loop's start in bytes (-1), +0x1C its end in bytes (0), +0x20 samples, +0x24 the loop's start in
//samples (-1), +0x28 the data's size again, +0x2C the loop's start in bytes again (-1). +0x0C of
//the file is its size
//
//the game doesn't read that header: it plays a stream from +0x800 by a row of a soundbank (every bank's
//head before its wave data, SBNK +0x50, has rows for the streams it plays: sb_generic has the
//music's, a level's its own), big endian, 0x24 bytes: +0 the hash, +4 samples, +8..+0x10 zero, +0x14
//the loop's start in samples (-1), +0x18 rate << 16 | flags << 8 | channels, +0x1C where the data ends
//in the file, +0x20 where the loop starts in the file (-1). 6229 of the disc's 6284 streams have one
//or more
//
//the data: blocks of 0x20, a channel's after the other, each 4 bytes of head (the sample before
//it, little endian, and the step index) and 56 samples of 4 bits, the high one first. the stream's
//feed (fn_803A5B80) decodes them with fn_80382410 into the voice's ring of PCM16, a standard IMA
//decoder (its two tables, 80552148 and 80553788, are the standard steps and index changes)
//
//a new one keeps the original's channels and rate, so the game sets its voices up as it always
//does: the file is resampled and its channels mapped to the stream's. it is as loud as the
//original (the gated RMS of both), unless the pack says otherwise
#include "ge.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ge
{
namespace
{

const uint32_t kHead = 0x800, kDetails = 0x40, kBlock = 0x20, kBlockSamples = 56;
const uint32_t kMagic = 0x5853554D, kDat8 = 0x38544144; //"MUSX", "DAT8" read little endian
const uint32_t kOnce = 2, kLooped = 3, kImaCodec = 1;
const int kSteps[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
	107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
	1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845,
	8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
const int kIndexChange[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

uint32_t Be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
void PutBe32(uint8_t* p, uint32_t v) { p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v); }
uint32_t Le32(const uint8_t* p) { return (uint32_t)p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
void PutLe32(uint8_t* p, uint32_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24); }

int Delta(int step, int nibble)
{
	int d = step >> 3;
	if (nibble & 4) d += step;
	if (nibble & 2) d += step >> 1;
	if (nibble & 1) d += step >> 2;
	return nibble & 8 ? -d : d;
}

//a block of one channel: 56 samples from history and index as the head says
void EncodeBlock(const int16_t* in, int16_t before, int& index, uint8_t* out)
{
	out[0] = uint8_t(before); out[1] = uint8_t((uint16_t)before >> 8);
	out[2] = uint8_t(index); out[3] = 0;
	int hist = before;
	for (uint32_t i = 0; i < kBlockSamples; ++i)
	{
		const int step = kSteps[index];
		const int diff = in[i] - hist;
		int nibble = 0, magnitude = std::abs(diff);
		if (diff < 0) nibble = 8;
		//the nearest of the 8 steps, not just the usual greedy pick: it costs nothing here
		int best = 0, bestError = 1 << 30;
		for (int n = 0; n < 8; ++n)
		{
			const int error = std::abs(magnitude - std::abs(Delta(step, n)));
			if (error < bestError) { bestError = error; best = n; }
		}
		nibble |= best;
		hist = std::clamp(hist + Delta(step, nibble), -32768, 32767);
		index = std::clamp(index + kIndexChange[nibble & 7], 0, 88);
		if (i & 1) out[4 + i / 2] |= uint8_t(nibble);
		else out[4 + i / 2] = uint8_t(nibble << 4);
	}
}

void DecodeBlock(const uint8_t* in, int16_t* out)
{
	int hist = (int16_t)(in[0] | in[1] << 8);
	int index = in[2] > 88 ? 0 : in[2];
	for (uint32_t i = 0; i < kBlockSamples; ++i)
	{
		const int nibble = i & 1 ? in[4 + i / 2] & 15 : in[4 + i / 2] >> 4;
		hist = std::clamp(hist + Delta(kSteps[index], nibble), -32768, 32767);
		index = std::clamp(index + kIndexChange[nibble & 7], 0, 88);
		out[i] = (int16_t)hist;
	}
}

//resampled with a windowed sinc, low-passed under the lower rate's half
std::vector<float> Resample(const std::vector<float>& in, int channels, size_t frames, uint32_t from, uint32_t to, size_t outFrames)
{
	if (from == to) return in;
	const int kZeros = 16, kPhases = 256;
	const double ratio = (double)to / from, cutoff = std::min(1.0, ratio) * 0.95;
	const int taps = kZeros * 2;
	const double scale = std::max(1.0, 1.0 / ratio); //the kernel widens when going down
	const int width = (int)std::ceil(taps * scale);
	std::vector<float> table((size_t)(kPhases + 1) * width);
	for (int p = 0; p <= kPhases; ++p)
		for (int t = 0; t < width; ++t)
		{
			const double x = (t - width / 2 + 1) - (double)p / kPhases; //from the output's place to the tap's
			const double xs = x * cutoff;
			const double sinc = std::fabs(xs) < 1e-9 ? 1.0 : std::sin(M_PI * xs) / (M_PI * xs);
			const double w = x / (width / 2.0);
			const double window = std::fabs(w) >= 1.0 ? 0.0 : 0.42 + 0.5 * std::cos(M_PI * w) + 0.08 * std::cos(2 * M_PI * w);
			table[(size_t)p * width + t] = (float)(sinc * window * cutoff);
		}
	std::vector<float> out(outFrames * channels);
	for (size_t o = 0; o < outFrames; ++o)
	{
		const double at = o / ratio;
		const int64_t whole = (int64_t)std::floor(at);
		const double fraction = at - whole;
		const int phase = (int)(fraction * kPhases);
		const float mix = (float)(fraction * kPhases - phase);
		const float* a = &table[(size_t)phase * width];
		const float* b = &table[(size_t)(phase + 1) * width];
		for (int c = 0; c < channels; ++c)
		{
			float sum = 0.0f;
			for (int t = 0; t < width; ++t)
			{
				const int64_t i = whole + t - width / 2 + 1;
				if (i < 0 || i >= (int64_t)frames) continue;
				sum += in[(size_t)i * channels + c] * (a[t] + (b[t] - a[t]) * mix);
			}
			out[o * channels + c] = sum;
		}
	}
	return out;
}

//the file's channels made the stream's: a mono file in every channel, one in mono mixed down, a
//stereo file in every pair of a stream of more, a share each (the game plays the pairs together: the
//layers of a level's music, the club's three), any other by turns
std::vector<float> MapChannels(const std::vector<float>& in, int from, int to, size_t frames)
{
	if (from == to) return in;
	std::vector<float> out(frames * to);
	const float share = from == 2 && to > 2 ? 2.0f / to : 1.0f;
	for (size_t f = 0; f < frames; ++f)
	{
		const float* src = &in[f * from];
		float* dst = &out[f * to];
		if (to == 1)
		{
			float sum = 0.0f;
			for (int c = 0; c < from; ++c) sum += src[c];
			dst[0] = sum / from;
			continue;
		}
		for (int c = 0; c < to; ++c) dst[c] = src[c % from] * share;
	}
	return out;
}

//what's heard of a stream: its pairs played together, left on left and right on right
std::vector<float> Mixed(const std::vector<float>& in, int channels, int& outChannels)
{
	outChannels = std::min(channels, 2);
	if (channels <= 2) return in;
	const size_t frames = in.size() / channels;
	std::vector<float> out(frames * 2, 0.0f);
	for (size_t f = 0; f < frames; ++f)
		for (int c = 0; c < channels; ++c) out[f * 2 + (c & 1)] += in[f * channels + c];
	return out;
}

//the RMS of the louder parts: 50 ms windows, the ones 40 dB under the loudest left out
double GatedRms(const float* samples, size_t count, uint32_t rate, int channels)
{
	const size_t window = std::max<size_t>(1, rate / 20) * channels;
	std::vector<double> power;
	for (size_t at = 0; at < count; at += window)
	{
		const size_t end = std::min(count, at + window);
		double sum = 0.0;
		for (size_t i = at; i < end; ++i) sum += (double)samples[i] * samples[i];
		power.push_back(sum / (end - at));
	}
	if (power.empty()) return 0.0;
	const double loudest = *std::max_element(power.begin(), power.end()), floor = loudest * 1e-4;
	double sum = 0.0;
	size_t n = 0;
	for (double p : power)
		if (p >= floor) { sum += p; ++n; }
	return n ? std::sqrt(sum / n) : 0.0;
}

} //namespace

std::vector<float> musx_resample(const SoundFile& file, uint32_t rate, size_t frames)
{
	return Resample(file.samples, file.channels, file.frames, file.rate, rate, frames);
}

bool musx_read(const std::vector<uint8_t>& file, MusxStream& out)
{
	if (file.size() < kHead || Le32(&file[0]) != kMagic || Le32(&file[kDetails]) != kDat8) return false;
	const uint8_t* d = &file[kDetails];
	out.dataSize = Le32(d + 0x04);
	out.channels = (int)Le32(d + 0x08);
	out.rate = Le32(d + 0x0C);
	out.codec = Le32(d + 0x10);
	out.looped = Le32(d + 0x14) == kLooped;
	out.samples = Le32(d + 0x20);
	out.loopStart = out.looped ? Le32(d + 0x24) : 0;
	out.loopBytes = out.looped ? Le32(d + 0x18) : 0;
	return out.channels >= 1 && out.channels <= 16 && out.rate >= 1000 && out.rate <= 96000;
}

bool musx_row_of(const uint8_t* row, uint32_t hash, const MusxStream& stream)
{
	return Be32(row) == hash && Be32(row + 4) == stream.samples && !Be32(row + 8) && !Be32(row + 0xC) && !Be32(row + 0x10) &&
		Be32(row + 0x18) >> 16 == stream.rate && (Be32(row + 0x18) & 0xFF) == (uint32_t)stream.channels && Be32(row + 0x1C) == kHead + stream.dataSize;
}

void musx_row_set(uint8_t* row, const MusxStream& stream)
{
	PutBe32(row + 4, stream.samples);
	PutBe32(row + 0x14, stream.looped ? stream.loopStart : 0xFFFFFFFF);
	PutBe32(row + 0x1C, kHead + stream.dataSize);
	PutBe32(row + 0x20, stream.looped ? kHead + stream.loopBytes : 0xFFFFFFFF);
}

size_t musx_size(const MusxStream& stream, const SoundFile& file)
{
	const size_t frames = musx_frames(stream, file);
	const size_t blocks = (frames + kBlockSamples - 1) / kBlockSamples;
	return (kHead + blocks * kBlock * stream.channels + kHead - 1) / kHead * kHead;
}

size_t musx_frames(const MusxStream& stream, const SoundFile& file)
{
	const size_t frames = file.loopEnd > 0 ? (size_t)file.loopEnd : file.frames;
	return (size_t)((double)frames * stream.rate / file.rate);
}

double musx_level(const std::vector<uint8_t>& file, const MusxStream& stream)
{
	if (stream.codec != kImaCodec || file.size() <= kHead) return 0.0;
	const size_t blocks = std::min<size_t>(stream.dataSize, file.size() - kHead) / kBlock / stream.channels;
	std::vector<float> samples(blocks * kBlockSamples * stream.channels);
	int16_t pcm[kBlockSamples];
	for (size_t b = 0; b < blocks; ++b)
		for (int c = 0; c < stream.channels; ++c)
		{
			DecodeBlock(&file[kHead + (b * stream.channels + c) * kBlock], pcm);
			for (uint32_t i = 0; i < kBlockSamples; ++i) samples[(b * kBlockSamples + i) * stream.channels + c] = pcm[i] / 32768.0f;
		}
	int mixChannels = 0;
	const std::vector<float> mix = Mixed(samples, stream.channels, mixChannels);
	return GatedRms(mix.data(), mix.size(), stream.rate, mixChannels);
}

std::vector<uint8_t> musx_make(const std::vector<uint8_t>& original, const MusxStream& stream, const SoundFile& file, double level, float volume, size_t frames)
{
	const size_t natural = musx_frames(stream, file), outFrames = frames ? frames : natural;
	const size_t inFrames = file.loopEnd > 0 ? (size_t)file.loopEnd : file.frames;
	std::vector<float> cut(file.samples.begin(), file.samples.begin() + inFrames * file.channels);
	std::vector<float> mapped = MapChannels(Resample(cut, file.channels, inFrames, file.rate, stream.rate, natural), file.channels, stream.channels, natural);
	cut.clear();
	mapped.resize(outFrames * stream.channels, 0.0f); //cut, or silence after it
	//as loud as the original, never clipping
	float gain = volume;
	int mixChannels = 0;
	const std::vector<float> mix = Mixed(mapped, stream.channels, mixChannels);
	const double own = GatedRms(mix.data(), mix.size(), stream.rate, mixChannels);
	if (level > 0.0 && own > 0.0) gain *= (float)(level / own);
	float peak = 0.0f;
	for (float s : mapped) peak = std::max(peak, std::fabs(s));
	if (peak * gain > 0.99f) gain = 0.99f / peak;
	const size_t blocks = (outFrames + kBlockSamples - 1) / kBlockSamples;
	const size_t dataSize = blocks * kBlock * stream.channels;
	std::vector<uint8_t> out(original.begin(), original.begin() + kHead);
	out.resize((kHead + dataSize + kHead - 1) / kHead * kHead, 0);
	std::vector<int16_t> pcm(blocks * kBlockSamples);
	for (int c = 0; c < stream.channels; ++c)
	{
		for (size_t i = 0; i < pcm.size(); ++i)
			pcm[i] = i < outFrames ? (int16_t)std::lround(std::clamp(mapped[i * stream.channels + c] * gain, -1.0f, 1.0f) * 32767.0f) : 0;
		int index = 0;
		int16_t before = 0;
		for (size_t b = 0; b < blocks; ++b)
		{
			uint8_t* block = &out[kHead + (b * stream.channels + c) * kBlock];
			EncodeBlock(&pcm[b * kBlockSamples], before, index, block);
			before = pcm[b * kBlockSamples + kBlockSamples - 1]; //the next block starts from the real sample, not the decoded one
		}
	}
	//the loop goes on a block: its start in blocks, as the original has it when it loops
	const size_t loopBlock = file.loopStart > 0 ? (size_t)((double)file.loopStart * stream.rate / file.rate) / kBlockSamples : 0;
	uint8_t* d = &out[kDetails];
	PutLe32(&out[0x0C], (uint32_t)out.size());
	PutLe32(d + 0x04, (uint32_t)dataSize);
	PutLe32(d + 0x20, (uint32_t)(blocks * kBlockSamples));
	PutLe32(d + 0x28, (uint32_t)dataSize);
	if (stream.looped)
	{
		const uint32_t loopBytes = (uint32_t)(std::min(loopBlock, blocks - 1) * kBlock * stream.channels);
		PutLe32(d + 0x14, kLooped);
		PutLe32(d + 0x18, loopBytes);
		PutLe32(d + 0x1C, (uint32_t)dataSize);
		PutLe32(d + 0x24, (uint32_t)(std::min(loopBlock, blocks - 1) * kBlockSamples));
		PutLe32(d + 0x2C, loopBytes);
	}
	return out;
}

} //namespace ge
