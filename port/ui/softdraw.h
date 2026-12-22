//Dear ImGui's triangles drawn on the CPU, for the windows of their own (popwindow.cpp)
//
//SDL's software renderer took 60 to 190 ms a picture: every bar as blended triangles, at twice the size for smooth
//text. nearly all of it is upright rectangles, so those are filled as rectangles, their edges and the letters by how much
//of a pixel they cover. anything else goes a triangle at a time
#pragma once
#ifdef GE_IMGUI
#include "imgui.h"
#include <cstdint>
#include <vector>

namespace ge
{

class SoftDraw
{
public:
	void Font(const unsigned char* rgba, int w, int h); //the atlas, white with an alpha
	void Target(uint32_t* xrgb, int stride, int w, int h) { m_pOut = xrgb; m_Stride = stride; m_W = w; m_H = h; }
	void Clear(uint32_t xrgb);
	//a command's: clip in pixels, sx sy from its points to pixels
	void Draw(const ImDrawVert* v, const ImDrawIdx* idx, unsigned count, const ImVec4& clip, float sx, float sy);
	void Picture(const uint32_t* rgba, int w, int h, const ImVec2& a, const ImVec2& b, const ImVec4& clip);

private:
	struct Corner { float x, y, u, v; ImU32 colour; };
	bool Rectangle(const Corner* q);
	void Triangle(const Corner& a, const Corner& b, const Corner& c);
	void Fill(float x0, float y0, float x1, float y1, ImU32 colour);
	void Letter(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, ImU32 colour);
	float Alpha(float u, float v) const; //of the atlas there, 0 to 1
	double Sum(float x, float y) const; //of the alphas left of and over there

	uint32_t* m_pOut{ nullptr };
	int m_Stride{}, m_W{}, m_H{};
	int m_X0{}, m_Y0{}, m_X1{}, m_Y1{}; //the clip
	int m_FontW{}, m_FontH{};
	std::vector<uint8_t> m_Alpha;
	std::vector<uint32_t> m_Sums;
	std::vector<double> m_Over, m_Under;
};

} //namespace ge
#endif
