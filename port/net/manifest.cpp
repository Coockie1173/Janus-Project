//the server's patch_manifest.json (its server/services/janus_manifest.py): the parts (.part files)
//its live patch is made of, each with the sha256 of its source. it's one of the publisher's files,
//asked for by name like the patch itself (net.cpp). the server only gives it with the patch it
//belongs to, on the US game's logins
//- a part we know, by its name and its sum, is on: no need to find it in the patch's words
//- a part of ours with another sum (a later revision, or only a comment changed) is looked for in
//  the words, as without a manifest
//- a feature with no part in it is off
#include "manifest.h"
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace ge
{

namespace
{

const uint32_t kFormat{ 1 };
const char* const kBuild{ "SJBE52" };
const int kMostNested{ 16 };

struct KnownPart { const char* name; const char* sum; PatchFeature feature; int version; };
const KnownPart kKnownParts[]{
	{ "client_owned_v2.4.part", "0deebc908956d87091cc2412dd43eb34745d6d944d3654587c2e82f292e31eb2", PatchFeature::Owned, 2 },
	{ "client_owned_v2.5.part", "8034140796c8a76ed2b185bc3df6e73beebb8a549ab0697d6b7d39f4e84d168c", PatchFeature::Owned, 3 },
	{ "client_owned_v2.6.part", "97dbd00c84920d2d59b68493ee3fba366261e0d1cabc8d908208d564d645ae4b", PatchFeature::Owned, 3 },
	{ "client_owned_v2.7.part", "2cbf958055510d86311818b38259bdf979f9e7616fc53a394c8ba86020ede678", PatchFeature::Owned, 3 },
	{ "char_select.part", "1c68b3020f0fdda4fc4ecc82760334592621f940fd1ec2d6e2e61f0e8bd4c0bc", PatchFeature::Characters, 1 },
	{ "welcome_msg.part", "69a5b2aff0ad09e0a13de944e0822a372d3517edc7add4dd815784cc9b05c817", PatchFeature::Welcome, 1 },
	{ "add_whites_estate.part", "d9735ed59567bba9871676b979ff7792e53fc82b8bbe1d6c9e5726d5e191e31b", PatchFeature::Estate, 1 },
	{ "outpost_tc_spawns.part", "581bd750c112d4ab54308e34a2d88d158b71e8701d87226029c3430d498ed238", PatchFeature::Outpost, 1 },
	{ "custom_maps.part", "5474e2426c9d833a3606802d0aa0a1c1284e1803edef6c729c970dfed01e781f", PatchFeature::Maps, 1 },
};
//a later one goes by how its name starts
const std::pair<const char*, PatchFeature> kFamilies[]{
	{ "client_owned", PatchFeature::Owned }, { "char_select", PatchFeature::Characters }, { "welcome_msg", PatchFeature::Welcome },
	{ "add_whites_estate", PatchFeature::Estate }, { "outpost_tc_spawns", PatchFeature::Outpost },
	{ "custom_maps", PatchFeature::Maps },
};

//as much of json as the manifest is, anything else in it is stepped over
class Reader
{
public:
	explicit Reader(const std::string& text) : m_At{ text.c_str() }, m_End{ m_At + text.size() } {}

	bool Take(char ch)
	{
		Space();
		if (m_At == m_End || *m_At != ch) return false;
		++m_At;
		return true;
	}
	bool AtEnd() { Space(); return m_At == m_End; }

	bool String(std::string& out)
	{
		out.clear();
		if (!Take('"')) return false;
		while (m_At != m_End && *m_At != '"')
		{
			if ((unsigned char)*m_At < 0x20) return false;
			if (*m_At == '\\')
			{
				if (++m_At == m_End) return false;
				if (*m_At == 'u') //no name or sum of ours has one
				{
					if (m_End - m_At < 5) return false;
					m_At += 5;
					out += '?';
					continue;
				}
			}
			out += *m_At++;
		}
		return Take('"');
	}

	bool Number(uint32_t& out)
	{
		Space();
		uint64_t value{ 0 };
		const char* from{ m_At };
		while (m_At != m_End && *m_At >= '0' && *m_At <= '9')
		{
			value = value * 10 + (uint64_t)(*m_At++ - '0');
			if (value > 0xFFFFFFFFu) return false;
		}
		out = (uint32_t)value;
		return m_At != from;
	}

	//{ "name": value, ... }, member(name) reads the value
	template <class T> bool Object(T member)
	{
		if (!Take('{')) return false;
		if (Take('}')) return true;
		std::string name;
		do
			if (!String(name) || !Take(':') || !member(name)) return false;
		while (Take(','));
		return Take('}');
	}

	bool Skip(int depth = 0)
	{
		if (depth > kMostNested) return false;
		Space();
		if (m_At == m_End) return false;
		std::string text;
		if (*m_At == '"') return String(text);
		if (*m_At == '{') return Object([&](const std::string&) { return Skip(depth + 1); });
		if (Take('['))
		{
			if (Take(']')) return true;
			do
				if (!Skip(depth + 1)) return false;
			while (Take(','));
			return Take(']');
		}
		const char* from{ m_At };
		while (m_At != m_End && (std::isalnum((unsigned char)*m_At) || std::strchr("+-.", *m_At))) ++m_At;
		return m_At != from;
	}

private:
	void Space() { while (m_At != m_End && std::strchr(" \t\r\n", *m_At) && *m_At) ++m_At; }
	const char* m_At;
	const char* m_End;
};

PatchFeature Family(const std::string& name)
{
	for (const auto& [start, feature] : kFamilies)
		if (name.compare(0, std::strlen(start), start) == 0) return feature;
	return PatchFeature::None;
}

void Add(std::string& list, const std::string& name)
{
	if (!list.empty()) list += ", ";
	list += name;
}

} //namespace

bool read_patch_manifest(const std::string& json, PatchManifest& manifest, std::string& why)
{
	manifest = {};
	uint32_t format{ 0 };
	std::string build;
	bool version{ false }, modules{ false };
	Reader in{ json };
	const bool read{ in.Object([&](const std::string& name)
	{
		if (name == "format") return in.Number(format);
		if (name == "build_id") return in.String(build);
		if (name == "game_version") return version = in.Number(manifest.gameVersion);
		if (name != "modules") return in.Skip();
		modules = true;
		return in.Object([&](const std::string& part)
		{
			std::string sum;
			if (!in.String(sum)) return false;
			manifest.modules.emplace_back(part, sum);
			return true;
		});
	}) && in.AtEnd() };
	if (!read) why = "it can't be read";
	else if (format != kFormat) why = "it's of format " + std::to_string(format);
	else if (build != kBuild) why = "it's for " + build;
	else if (!version || !modules) why = "it has no game version or no parts";
	else return true;
	return false;
}

PatchFeatures patch_features(const PatchManifest& manifest)
{
	PatchFeatures f;
	f.owned = f.characters = f.welcome = f.estate = f.outpost = f.maps = PatchState::Off;
	for (const auto& [name, sum] : manifest.modules)
	{
		const PatchFeature feature{ Family(name) };
		const KnownPart* known{ nullptr };
		for (const KnownPart& k : kKnownParts)
			if (name == k.name && sum == k.sum) known = &k;
		Add(feature == PatchFeature::None ? f.others : known ? f.known : f.changed, name);
		PatchState* state{ nullptr };
		switch (feature)
		{
		case PatchFeature::Owned: state = &f.owned; break;
		case PatchFeature::Characters: state = &f.characters; break;
		case PatchFeature::Welcome: state = &f.welcome; break;
		case PatchFeature::Estate: state = &f.estate; break;
		case PatchFeature::Outpost: state = &f.outpost; break;
		case PatchFeature::Maps: state = &f.maps; break;
		case PatchFeature::None: break;
		}
		if (!state) continue;
		if (!known) { if (*state == PatchState::Off) *state = PatchState::Words; continue; }
		*state = PatchState::On;
		if (feature == PatchFeature::Owned) f.ownedVersion = known->version;
	}
	return f;
}

} //namespace ge
