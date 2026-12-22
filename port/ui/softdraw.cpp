#include "ui/softdraw.h"
#ifdef GE_IMGUI
#include <algorithm>
#include <cmath>

namespace ge
{
namespace
{
uint32_t Xrgb(ImU32 c) { return (c >> IM_COL32_R_SHIFT & 0xFF) << 16 | (c >> IM_COL32_G_SHIFT & 0xFF) << 8 | (c >> IM_COL32_B_SHIFT & 0xFF); }
int Opacity(ImU32 c) { const int a = (int)(c >> IM_COL32_A_SHIFT & 0xFF); return a + (a >> 7); } //of 256

uint32_t Blend(uint32_t under, uint32_t over, uint32_t part) //part of 256
{
	const uint32_t rb = ((under & 0xFF00FF) * (256 - part) + (over & 0xFF00FF) * part) >> 8 & 0xFF00FF;
	const uint32_t g = ((under & 0xFF00) * (256 - part) + (over & 0xFF00) * part) >> 8 & 0xFF00;
	return rb | g;
}
//how much of pixel i is between a and b
float Covered(int i, float a, float b) { return std::max(0.0f, std::min((float)i + 1, b) - std::max((float)i, a)); }
} //namespace

void SoftDraw::Font(const unsigned char* rgba, int w, int h)
{
	m_FontW = w;
	m_FontH = h;
	m_Alpha.resize((size_t)w * h);
	m_Sums.assign((size_t)(w + 1) * (h + 1), 0);
	for (int y = 0; y < h; ++y)
	{
		uint32_t row = 0;
		for (int x = 0; x < w; ++x)
		{
			const uint8_t a = rgba[((size_t)y * w + x) * 4 + 3];
			m_Alpha[(size_t)y * w + x] = a;
			row += a;
			m_Sums[(size_t)(y + 1) * (w + 1) + x + 1] = m_Sums[(size_t)y * (w + 1) + x + 1] + row;
		}
	}
}

double SoftDraw::Sum(float x, float y) const
{
	x = std::clamp(x, 0.0f, (float)m_FontW);
	y = std::clamp(y, 0.0f, (float)m_FontH);
	const int ix = std::min((int)x, m_FontW - 1), iy = std::min((int)y, m_FontH - 1);
	const double fx = x - (float)ix, fy = y - (float)iy;
	const uint32_t* s = &m_Sums[(size_t)iy * (m_FontW + 1) + ix];
	const uint32_t* t = s + m_FontW + 1;
	return (s[0] * (1 - fx) + s[1] * fx) * (1 - fy) + (t[0] * (1 - fx) + t[1] * fx) * fy;
}

float SoftDraw::Alpha(float u, float v) const
{
	const float x = std::clamp(u * (float)m_FontW - 0.5f, 0.0f, (float)(m_FontW - 1)), y = std::clamp(v * (float)m_FontH - 0.5f, 0.0f, (float)(m_FontH - 1));
	const int ix = std::min((int)x, m_FontW - 2), iy = std::min((int)y, m_FontH - 2);
	const float fx = x - (float)ix, fy = y - (float)iy;
	const uint8_t* s = &m_Alpha[(size_t)iy * m_FontW + ix];
	const uint8_t* t = s + m_FontW;
	return ((s[0] * (1 - fx) + s[1] * fx) * (1 - fy) + (t[0] * (1 - fx) + t[1] * fx) * fy) / 255;
}

void SoftDraw::Clear(uint32_t xrgb)
{
	for (int y = 0; y < m_H; ++y) std::fill_n(m_pOut + (size_t)y * m_Stride, m_W, xrgb);
}

void SoftDraw::Picture(const uint32_t* rgba, int w, int h, const ImVec2& a, const ImVec2& b, const ImVec4& clip)
{
	const int left = (int)std::lround(a.x), top = (int)std::lround(a.y), wide = (int)std::lround(b.x) - left, high = (int)std::lround(b.y) - top;
	if (wide <= 0 || high <= 0) return;
	const int x0 = std::max({ 0, left, (int)clip.x }), x1 = std::min({ m_W, left + wide, (int)clip.z });
	const int y0 = std::max({ 0, top, (int)clip.y }), y1 = std::min({ m_H, top + high, (int)clip.w });
	for (int y = y0; y < y1; ++y)
	{
		const uint32_t* from = rgba + (size_t)((int64_t)(y - top) * h / high) * w;
		uint32_t* out = m_pOut + (size_t)y * m_Stride;
		const auto turned = [](uint32_t c) { return (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF); }; //r g b a to x r g b
		if (wide == w) for (int x = x0; x < x1; ++x) out[x] = turned(from[x - left]);
		else for (int x = x0; x < x1; ++x) out[x] = turned(from[(int64_t)(x - left) * w / wide]);
	}
}

void SoftDraw::Fill(float x0, float y0, float x1, float y1, ImU32 colour)
{
	const int left = std::max(m_X0, (int)std::floor(x0)), right = std::min(m_X1, (int)std::ceil(x1));
	const int top = std::max(m_Y0, (int)std::floor(y0)), bottom = std::min(m_Y1, (int)std::ceil(y1));
	const uint32_t c = Xrgb(colour);
	const int opacity = Opacity(colour);
	if (left >= right || !opacity) return;
	for (int y = top; y < bottom; ++y)
	{
		uint32_t* out = m_pOut + (size_t)y * m_Stride;
		const float part = Covered(y, y0, y1) * (float)opacity;
		const auto edge = [&](int x) { out[x] = Blend(out[x], c, (uint32_t)(part * Covered(x, x0, x1) + 0.5f)); };
		edge(left);
		if (right - left > 1) edge(right - 1);
		const uint32_t whole = (uint32_t)(part + 0.5f);
		if (whole >= 256) std::fill(out + left + 1, out + std::max(left + 1, right - 1), c);
		else for (int x = left + 1; x < right - 1; ++x) out[x] = Blend(out[x], c, whole);
	}
}

//each pixel takes the mean of the part of the atlas under it, so a big letter drawn small stays smooth
void SoftDraw::Letter(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, ImU32 colour)
{
	const int left = std::max(m_X0, (int)std::floor(x0)), right = std::min(m_X1, (int)std::ceil(x1));
	const int top = std::max(m_Y0, (int)std::floor(y0)), bottom = std::min(m_Y1, (int)std::ceil(y1));
	if (left >= right || top >= bottom || x1 <= x0 || y1 <= y0) return;
	const float px = (u1 - u0) * (float)m_FontW / (x1 - x0), py = (v1 - v0) * (float)m_FontH / (y1 - y0); //of the atlas a pixel
	if (px == 0 || py == 0) return;
	const uint32_t c = Xrgb(colour);
	const double part = Opacity(colour) / 255.0 / (px * py);
	const auto sums = [&](std::vector<double>& to, int y)
	{
		const float v = v0 * (float)m_FontH + (std::clamp((float)y, y0, y1) - y0) * py;
		for (int x = left; x <= right; ++x) to[x - left] = Sum(u0 * (float)m_FontW + (std::clamp((float)x, x0, x1) - x0) * px, v);
	};
	m_Over.resize(right - left + 1);
	m_Under.resize(right - left + 1);
	sums(m_Over, top);
	for (int y = top; y < bottom; ++y)
	{
		sums(m_Under, y + 1);
		uint32_t* out = m_pOut + (size_t)y * m_Stride + left;
		for (int i = 0; i < right - left; ++i)
			if (const int a = (int)((m_Under[i + 1] - m_Under[i] - m_Over[i + 1] + m_Over[i]) * part + 0.5); a > 0) out[i] = Blend(out[i], c, (uint32_t)std::min(a, 256));
		m_Over.swap(m_Under);
	}
}

//q: a rectangle's corners, one after the other round it. false: it's something else
bool SoftDraw::Rectangle(const Corner* q)
{
	if (q[0].y != q[1].y || q[2].y != q[3].y || q[0].x != q[3].x || q[1].x != q[2].x || q[1].x < q[0].x || q[3].y < q[0].y) return false;
	const bool plain = q[0].u == q[2].u && q[0].v == q[2].v && q[0].u == q[1].u && q[0].v == q[1].v;
	if (!plain && (q[0].v != q[1].v || q[2].v != q[3].v || q[0].u != q[3].u || q[1].u != q[2].u)) return false;
	if (q[0].colour != q[1].colour || q[0].colour != q[2].colour || q[0].colour != q[3].colour) return false;
	if (plain) Fill(q[0].x, q[0].y, q[2].x, q[2].y, q[0].colour); //(the atlas's white pixel)
	else Letter(q[0].x, q[0].y, q[2].x, q[2].y, q[0].u, q[0].v, q[2].u, q[2].v, q[0].colour);
	return true;
}

//a pixel is in it when its middle is; one on a side two share is in one of them, or it'd be blended twice
void SoftDraw::Triangle(const Corner& a, const Corner& b, const Corner& c)
{
	const Corner* p[3] = { &a, &b, &c };
	const float low = -30000, high = 30000;
	int64_t X[3], Y[3];
	for (int k = 0; k < 3; ++k)
	{
		if (!(p[k]->x > low && p[k]->x < high && p[k]->y > low && p[k]->y < high)) return;
		X[k] = std::lround(p[k]->x * 256);
		Y[k] = std::lround(p[k]->y * 256);
	}
	int64_t area = (X[1] - X[0]) * (Y[2] - Y[0]) - (Y[1] - Y[0]) * (X[2] - X[0]);
	if (!area) return;
	if (area < 0)
	{
		std::swap(X[1], X[2]);
		std::swap(Y[1], Y[2]);
		std::swap(p[1], p[2]);
		area = -area;
	}
	const int top = std::max<int>(m_Y0, (int)(std::min({ Y[0], Y[1], Y[2] }) >> 8)), bottom = std::min<int>(m_Y1, (int)(std::max({ Y[0], Y[1], Y[2] }) >> 8) + 1);

	//red, green, blue, alpha, u, v at the first corner and how they change
	float at[6], dx[6], dy[6];
	const auto of = [](const Corner& q, int i) { return i == 4 ? q.u : i == 5 ? q.v : (float)(q.colour >> (i == 0 ? IM_COL32_R_SHIFT : i == 1 ? IM_COL32_G_SHIFT : i == 2 ? IM_COL32_B_SHIFT : IM_COL32_A_SHIFT) & 0xFF); };
	const float ex = (float)(X[1] - X[0]) / 256, ey = (float)(Y[1] - Y[0]) / 256, fx = (float)(X[2] - X[0]) / 256, fy = (float)(Y[2] - Y[0]) / 256, inv = 65536 / (float)area;
	for (int i = 0; i < 6; ++i)
	{
		at[i] = of(*p[0], i);
		const float e = of(*p[1], i) - at[i], f = of(*p[2], i) - at[i];
		dx[i] = (e * fy - f * ey) * inv;
		dy[i] = (f * ex - e * fx) * inv;
	}
	const bool plain = a.u == b.u && a.v == b.v && a.u == c.u && a.v == c.v, even = a.colour == b.colour && a.colour == c.colour;
	const float solid = plain ? Alpha(a.u, a.v) : 1;
	for (int y = top; y < bottom; ++y)
	{
		int64_t from = m_X0, to = m_X1; //the row's pixels in it
		const int64_t my = ((int64_t)y << 8) + 128;
		for (int k = 0; k < 3 && from < to; ++k)
		{
			const int n = (k + 1) % 3;
			const int64_t wx = X[n] - X[k], wy = Y[n] - Y[k];
			int64_t e = wx * (my - Y[k]) - wy * (128 - X[k]); //at pixel 0
			if (!(wy < 0 || (wy == 0 && wx > 0))) --e; //a right or a bottom side's pixels are the next one's
			const int64_t step = -wy * 256;
			if (step > 0) from = std::max(from, e >= 0 ? -(e / step) : (-e + step - 1) / step);
			else if (step < 0) to = std::min(to, e >= 0 ? e / -step + 1 : -((-e + -step - 1) / -step) + 1);
			else if (e < 0) to = from;
		}
		if (from >= to) continue;
		uint32_t* out = m_pOut + (size_t)y * m_Stride;
		const float rx = (float)from + 0.5f - (float)X[0] / 256, ry = (float)y + 0.5f - (float)Y[0] / 256;
		float v[6];
		for (int i = 0; i < 6; ++i) v[i] = at[i] + dx[i] * rx + dy[i] * ry;
		const uint32_t c0 = Xrgb(a.colour);
		if (plain && even)
		{
			const uint32_t part = (uint32_t)(solid * (float)Opacity(a.colour) + 0.5f);
			for (int64_t x = from; x < to; ++x) out[x] = Blend(out[x], c0, part);
			continue;
		}
		for (int64_t x = from; x < to; ++x)
		{
			const float alpha = std::clamp(v[3], 0.0f, 255.0f) * (256 / 255.0f) * (plain ? solid : Alpha(v[4], v[5]));
			const auto byte = [](float f) { return (uint32_t)std::clamp(f + 0.5f, 0.0f, 255.0f); };
			out[x] = Blend(out[x], even ? c0 : byte(v[0]) << 16 | byte(v[1]) << 8 | byte(v[2]), std::min(256u, (uint32_t)(alpha + 0.5f)));
			for (int i = 0; i < 6; ++i) v[i] += dx[i];
		}
	}
}

void SoftDraw::Draw(const ImDrawVert* v, const ImDrawIdx* idx, unsigned count, const ImVec4& clip, float sx, float sy)
{
	m_X0 = std::max(0, (int)clip.x);
	m_Y0 = std::max(0, (int)clip.y);
	m_X1 = std::min(m_W, (int)clip.z);
	m_Y1 = std::min(m_H, (int)clip.w);
	if (m_X0 >= m_X1 || m_Y0 >= m_Y1) return;
	const auto corner = [&](unsigned i) { const ImDrawVert& q = v[idx[i]]; return Corner{ q.pos.x * sx, q.pos.y * sy, q.uv.x, q.uv.y, q.col }; };
	for (unsigned i = 0; i + 2 < count; i += 3)
	{
		const Corner a = corner(i), b = corner(i + 1), c = corner(i + 2);
		if (i + 5 < count && idx[i + 3] == idx[i] && idx[i + 4] == idx[i + 2]) //a b c, a c d
		{
			const Corner q[4] = { a, b, c, corner(i + 5) };
			if (Rectangle(q))
			{
				i += 3;
				continue;
			}
		}
		Triangle(a, b, c);
	}
}

} //namespace ge
#endif
