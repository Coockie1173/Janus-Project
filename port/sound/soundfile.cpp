//sound files of the port's own and the audio packs': read into floats, any channels and rate
//
//.wav of PCM 8, 16, 24 or 32 bits or of floats (the extensible header too), with its loop when
//it has a smpl chunk (what Wavosaur, Awave and vgmstream's exports write). .ogg, .mp3 and .flac
//when the build has their decoders (codecs.cpp)
#include "ge.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace ge
{
namespace
{

uint32_t Le(const uint8_t* p, int bytes)
{
	uint32_t v = 0;
	for (int i = 0; i < bytes; ++i) v |= (uint32_t)p[i] << (8 * i);
	return v;
}

float Sample(const uint8_t* p, int bits, bool isFloat)
{
	if (isFloat)
	{
		const uint32_t v = Le(p, 4);
		float f;
		std::memcpy(&f, &v, 4);
		return std::isfinite(f) ? f : 0.0f;
	}
	switch (bits)
	{
	case 8: return ((int)p[0] - 128) / 128.0f;
	case 16: return (int16_t)Le(p, 2) / 32768.0f;
	case 24: return (int32_t)(Le(p, 3) << 8) / 2147483648.0f;
	default: return (int32_t)Le(p, 4) / 2147483648.0f;
	}
}

//the chunks of a .wav: its format, where the samples are and the loop. with samples false only the head is read
bool ReadWav(const std::string& path, SoundFile& out, bool samples)
{
	std::ifstream in(std::filesystem::path(path), std::ios::binary);
	if (!in) return false;
	uint8_t riff[12];
	if (!in.read((char*)riff, 12) || std::memcmp(riff, "RIFF", 4) || std::memcmp(riff + 8, "WAVE", 4)) return false;
	int format = 0, bits = 0;
	uint64_t data = 0, dataSize = 0;
	in.seekg(0, std::ios::end);
	const uint64_t fileSize = (uint64_t)in.tellg();
	for (uint64_t at = 12; at + 8 <= fileSize;)
	{
		uint8_t chunk[8];
		in.seekg((std::streamoff)at);
		if (!in.read((char*)chunk, 8)) break;
		const uint32_t size = Le(chunk + 4, 4);
		const uint64_t body = at + 8;
		if (!std::memcmp(chunk, "fmt ", 4) && size >= 16)
		{
			uint8_t f[40] = {};
			in.read((char*)f, std::min<uint32_t>(size, sizeof f));
			format = (int)Le(f, 2);
			out.channels = (int)Le(f + 2, 2);
			out.rate = Le(f + 4, 4);
			bits = (int)Le(f + 14, 2);
			if (format == 0xFFFE && size >= 26) format = (int)Le(f + 24, 2); //extensible: the real format is the start of its sub-format
		}
		else if (!std::memcmp(chunk, "data", 4))
		{
			data = body;
			dataSize = std::min<uint64_t>(size, fileSize - body);
		}
		else if (!std::memcmp(chunk, "smpl", 4) && size >= 36 + 24)
		{
			uint8_t s[36 + 24];
			in.read((char*)s, sizeof s);
			if (Le(s + 28, 4) > 0) //the first loop: its start and end, the end's sample played too
			{
				out.loopStart = Le(s + 36 + 8, 4);
				out.loopEnd = (int64_t)Le(s + 36 + 12, 4) + 1;
			}
		}
		at = body + size + (size & 1);
	}
	const bool isFloat = format == 3 && bits == 32;
	if (!data || out.channels < 1 || out.channels > 16 || !out.rate || (format != 1 && !isFloat) || (bits != 8 && bits != 16 && bits != 24 && bits != 32)) return false;
	const size_t bytes = (size_t)bits / 8, frame = bytes * out.channels;
	out.frames = dataSize / frame;
	if (!samples) return out.frames > 0;
	std::vector<uint8_t> raw(out.frames * frame);
	in.clear();
	in.seekg((std::streamoff)data);
	in.read((char*)raw.data(), (std::streamsize)raw.size());
	out.samples.resize(out.frames * out.channels);
	for (size_t i = 0; i < out.samples.size(); ++i) out.samples[i] = Sample(&raw[i * bytes], bits, isFloat);
	return out.frames > 0;
}

std::string Extension(const std::string& path)
{
	const size_t dot = path.find_last_of('.');
	std::string e = dot == std::string::npos ? std::string() : path.substr(dot + 1);
	std::transform(e.begin(), e.end(), e.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
	return e;
}

} //namespace

bool sound_file_kind(const std::string& path)
{
	return Extension(path) == "wav" || sound_codec_kind(Extension(path));
}

bool sound_file_read(const std::string& path, SoundFile& out, bool samples)
{
	out = SoundFile{};
	bool ok = false;
	if (Extension(path) == "wav") ok = ReadWav(path, out, samples);
	else if (sound_codec_kind(Extension(path))) ok = sound_codec_read(path, Extension(path), out, samples);
	if (!ok) return false;
	if (out.loopStart >= (int64_t)out.frames || out.loopEnd <= out.loopStart) out.loopStart = out.loopEnd = -1;
	if (out.loopEnd > (int64_t)out.frames) out.loopEnd = (int64_t)out.frames;
	return true;
}

} //namespace ge
