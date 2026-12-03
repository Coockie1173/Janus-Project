//the game's sound: no clicks, walls and floors in the way, height, .wav sounds of the port's own, audio packs
#pragma once
#include "guest.h"

namespace ge
{

//sound.cpp
void install_sound();

//occlusion.cpp
void install_occlusion(); //after install_mods
bool occlusion(); //sounds behind a wall or a floor are quieter
void set_occlusion(bool on);
//for a sound of the port's own at place (the traces end low and high above it): 1 in the open,
//less behind the level, on the game's thread
float occlusion_gain(const PPCContext& c, const float place[3], float low, float high);

//height.cpp
void install_height();
bool sound_height(); //sounds above and below the listener are muffled
void set_sound_height(bool on);

//customsound.cpp
int custom_sound_load(const std::string& path); //a .wav, -1 when it can't be read
void custom_sound_play(int sound, const float* pPlace, float volume); //at a place in the world, or nullptr for no place
//audiopacks.cpp
void install_audio_packs(); //before the game runs
void audio_packs_frame(); //once a frame, on the game's thread
void audio_packs_read(uint32_t request); //the file system starts reading a piece of a request (files.cpp)
std::vector<uint32_t> audio_streams_playing(); //the streams the game read in the last few seconds, by hash
std::vector<uint32_t> audio_samples_playing(); //the soundbanks' samples voices started on in the last 3 seconds
std::vector<uint32_t> audio_sounds_asked(); //the sounds (2D7xxxxx) the game asked for in the last 3 seconds
void audio_sound_asked(uint32_t hash); //sound.cpp's hook on ge_sound_details
int audio_pack_count(); //by name
const std::string& audio_pack_name(int pack);
std::string audio_pack_about(int pack); //what it has, for the menu
bool audio_pack_on(int pack);
void set_audio_pack_on(int pack, bool on); //its files go in once the streams they replace aren't playing
std::string audio_packs_saved(bool on); //for the settings file: the packs turned on (true), the modpacks' turned off (false)

//soundfile.cpp
struct SoundFile
{
	std::vector<float> samples; //a frame after the other, -1 to 1
	int channels{};
	uint32_t rate{};
	size_t frames{};
	int64_t loopStart{ -1 }, loopEnd{ -1 }; //in frames, -1 for none
};
bool sound_file_kind(const std::string& path); //a kind of file sound_file_read reads (by its extension)
bool sound_file_read(const std::string& path, SoundFile& out, bool samples = true); //samples false: only what it is

//codecs.cpp
bool sound_codec_kind(const std::string& extension); //"ogg", "mp3", "flac", when the build has their decoders
bool sound_codec_read(const std::string& path, const std::string& extension, SoundFile& out, bool samples);

//dsp.cpp: DSP ADPCM, the soundbanks' samples
struct DspContext { uint8_t predScale{}; int16_t yn1{}, yn2{}; }; //where a sample starts or loops: the frame's head byte and the history
void dsp_coefs(const int16_t* pcm, size_t count, int16_t coefs[16]); //the 8 predictor pairs for a sound
//frames of 8 bytes for every 14 samples (the last filled out with silence), and the context at the start and at loopStart
std::vector<uint8_t> dsp_encode(const int16_t* pcm, size_t count, const int16_t coefs[16], size_t loopStart, DspContext& start, DspContext& loop);
void dsp_decode(const uint8_t* frames, size_t count, const int16_t coefs[16], int16_t* out);

//musx.cpp: the game's sound streams
struct MusxStream { int channels{}; uint32_t rate{}, codec{}, samples{}, dataSize{}, loopStart{}, loopBytes{}; bool looped{}; };
bool musx_read(const std::vector<uint8_t>& file, MusxStream& out); //a stream's header (its first 0x800 bytes will do)
size_t musx_frames(const MusxStream& stream, const SoundFile& file); //the frames a file makes in the stream's place
size_t musx_size(const MusxStream& stream, const SoundFile& file); //and the bytes. both from the file's head only
double musx_level(const std::vector<uint8_t>& file, const MusxStream& stream); //how loud a stream is heard, its pairs together (gated RMS, 0 to 1)
std::vector<float> musx_resample(const SoundFile& file, uint32_t rate, size_t frames); //its samples at another rate, frames of them
//a soundbank's row for a stream (what the game plays it by, not the stream's header): 0x24 bytes from
//its hash, the stream's length, loop and where its data ends set to the stream's
const uint32_t kMusxRowSize = 0x24;
bool musx_row_of(const uint8_t* row, uint32_t hash, const MusxStream& stream); //row is the stream's
void musx_row_set(uint8_t* row, const MusxStream& stream);
//the file as a stream in the place of original: its channels and rate, as loud as level (0: as it is) times
//volume, frames long (0: as long as the file is)
std::vector<uint8_t> musx_make(const std::vector<uint8_t>& original, const MusxStream& stream, const SoundFile& file, double level, float volume, size_t frames = 0);

} //namespace ge
