//the audio packs' compressed files: .ogg (stb_vorbis), .mp3 (dr_mp3), .flac (dr_flac)
//
//their sources come from tools/get_audio_codecs.sh into build/deps/audio; without them a build reads
//.wav only (GE_AUDIO_CODECS unset). a file is read whole and decoded from memory
//
//an .ogg's loop is its LOOPSTART and LOOPLENGTH (or LOOPEND) comments, in samples, as RPG Maker and
//most game rips have them
#include "ge.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

#ifdef GE_AUDIO_CODECS
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
#undef L
#undef C
#undef R
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#include "dr_flac.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#endif

namespace ge
{
namespace
{

#ifdef GE_AUDIO_CODECS
std::vector<uint8_t> ReadAll(const std::string& path)
{
	std::ifstream in(std::filesystem::path(path), std::ios::binary);
	return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

int64_t Comment(stb_vorbis* v, const char* key)
{
	const stb_vorbis_comment comments = stb_vorbis_get_comment(v);
	const size_t length = std::strlen(key);
	for (int i = 0; i < comments.comment_list_length; ++i)
	{
		const char* c = comments.comment_list[i];
		size_t same = 0;
		while (same < length && c[same] && std::toupper((unsigned char)c[same]) == key[same]) ++same;
		if (same == length && c[length] == '=') return std::strtoll(c + length + 1, nullptr, 10);
	}
	return -1;
}

bool ReadOgg(const std::vector<uint8_t>& bytes, SoundFile& out, bool samples)
{
	int error = 0;
	stb_vorbis* v = stb_vorbis_open_memory(bytes.data(), (int)bytes.size(), &error, nullptr);
	if (!v) return false;
	const stb_vorbis_info info = stb_vorbis_get_info(v);
	out.channels = info.channels;
	out.rate = info.sample_rate;
	out.frames = stb_vorbis_stream_length_in_samples(v);
	const int64_t start = Comment(v, "LOOPSTART"), length = Comment(v, "LOOPLENGTH"), end = Comment(v, "LOOPEND");
	if (start >= 0)
	{
		out.loopStart = start;
		out.loopEnd = length > 0 ? start + length : end > start ? end : -1;
		if (out.loopEnd < 0) out.loopEnd = (int64_t)out.frames;
	}
	if (samples && out.channels > 0)
	{
		out.samples.resize(out.frames * out.channels);
		size_t got = 0;
		while (got < out.frames)
		{
			const int n = stb_vorbis_get_samples_float_interleaved(v, out.channels, &out.samples[got * out.channels], (int)std::min<size_t>(4096, out.frames - got) * out.channels);
			if (n <= 0) break;
			got += (size_t)n;
		}
		out.frames = got;
		out.samples.resize(got * out.channels);
	}
	stb_vorbis_close(v);
	return out.channels > 0 && out.frames > 0;
}

bool ReadMp3(const std::vector<uint8_t>& bytes, SoundFile& out, bool samples)
{
	drmp3 mp3;
	if (!drmp3_init_memory(&mp3, bytes.data(), bytes.size(), nullptr)) return false;
	out.channels = (int)mp3.channels;
	out.rate = mp3.sampleRate;
	out.frames = (size_t)drmp3_get_pcm_frame_count(&mp3);
	if (samples)
	{
		drmp3_seek_to_pcm_frame(&mp3, 0);
		out.samples.resize(out.frames * out.channels);
		out.frames = (size_t)drmp3_read_pcm_frames_f32(&mp3, out.frames, out.samples.data());
		out.samples.resize(out.frames * out.channels);
	}
	drmp3_uninit(&mp3);
	return out.channels > 0 && out.frames > 0;
}

bool ReadFlac(const std::vector<uint8_t>& bytes, SoundFile& out, bool samples)
{
	drflac* flac = drflac_open_memory(bytes.data(), bytes.size(), nullptr);
	if (!flac) return false;
	out.channels = flac->channels;
	out.rate = flac->sampleRate;
	out.frames = (size_t)flac->totalPCMFrameCount;
	if (samples)
	{
		out.samples.resize(out.frames * out.channels);
		out.frames = (size_t)drflac_read_pcm_frames_f32(flac, out.frames, out.samples.data());
		out.samples.resize(out.frames * out.channels);
	}
	drflac_close(flac);
	return out.channels > 0 && out.frames > 0;
}
#endif

} //namespace

bool sound_codec_kind(const std::string& extension)
{
#ifdef GE_AUDIO_CODECS
	return extension == "ogg" || extension == "mp3" || extension == "flac";
#else
	(void)extension;
	return false;
#endif
}

bool sound_codec_read(const std::string& path, const std::string& extension, SoundFile& out, bool samples)
{
#ifdef GE_AUDIO_CODECS
	const std::vector<uint8_t> bytes = ReadAll(path);
	if (bytes.empty()) return false;
	if (extension == "ogg") return ReadOgg(bytes, out, samples);
	if (extension == "mp3") return ReadMp3(bytes, out, samples);
	if (extension == "flac") return ReadFlac(bytes, out, samples);
#else
	(void)path; (void)extension; (void)out; (void)samples;
#endif
	return false;
}

} //namespace ge
