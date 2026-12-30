//patch_manifest.json: which parts the server's live patch is made of (manifest.cpp)
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ge
{

struct PatchManifest
{
	uint32_t gameVersion{ 0 };
	std::vector<std::pair<std::string, std::string>> modules; //a part's file name, the sha256 of its source
};
bool read_patch_manifest(const std::string& json, PatchManifest& manifest, std::string& why); //false: not one we can go by, and why

//the parts of a patch that are done here, our own way
enum class PatchFeature { None, Owned, Characters, Welcome, Estate, Outpost, Maps };
//what's known of one: by the patch's words when there's no manifest, or when the part isn't one we know
enum class PatchState { Words, On, Off };
struct PatchFeatures
{
	int ownedVersion{ 0 }; //when owned is On
	PatchState owned{ PatchState::Words }, characters{ PatchState::Words }, welcome{ PatchState::Words }, estate{ PatchState::Words }, outpost{ PatchState::Words }, maps{ PatchState::Words };
	std::string known, changed, others; //the parts done here, those of another revision than ours, the rest
};
PatchFeatures patch_features(const PatchManifest& manifest);

} //namespace ge
