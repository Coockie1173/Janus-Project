//DSP ADPCM, what the Wii's DSP plays from memory: the soundbanks' samples are it
//
//frames of 8 bytes for 14 samples: a byte of predictor << 4 | scale, then 14 nibbles. a sample is
//(nibble << scale << 11) + 1024 + c1 * yn1 + c2 * yn2, >> 11, clamped, with c1 and c2 the predictor's
//pair of the sample's 8 (2048 is 1)
//
//the 8 pairs: the best second order predictor of every frame (least squares), grouped into 8 by
//k-means. each frame then takes the predictor and scale with the least error, run through the
//decoder itself so its history is what the DSP's will be
#include "ge.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ge
{
namespace
{

const int kFrameSamples = 14, kFrameBytes = 8, kPredictors = 8, kScales = 13;

int16_t Clamp16(int v) { return (int16_t)std::clamp(v, -32768, 32767); }

//the best (a1, a2) for a frame: x[n] ~ a1 x[n-1] + a2 x[n-2]
bool FramePredictor(const int16_t* x, size_t at, size_t count, double& a1, double& a2)
{
	double r11 = 0, r12 = 0, r22 = 0, r01 = 0, r02 = 0;
	for (int i = 0; i < kFrameSamples && at + i < count; ++i)
	{
		const double x0 = x[at + i], x1 = at + i >= 1 ? x[at + i - 1] : 0, x2 = at + i >= 2 ? x[at + i - 2] : 0;
		r11 += x1 * x1; r12 += x1 * x2; r22 += x2 * x2; r01 += x0 * x1; r02 += x0 * x2;
	}
	const double det = r11 * r22 - r12 * r12;
	if (std::fabs(det) < 1e-3 || r11 < 1.0) return false;
	a1 = (r01 * r22 - r02 * r12) / det;
	a2 = (r02 * r11 - r01 * r12) / det;
	//a stable filter only: its poles inside the unit circle
	return std::fabs(a2) < 1.0 && std::fabs(a1) < 1.0 - a2;
}

struct FrameOut { int predictor, scale; int16_t yn1, yn2; uint8_t bytes[kFrameBytes]; double error; };

//a frame with one predictor and scale, from the history the decoder has
void TryFrame(const int16_t* x, size_t at, size_t count, const int16_t* coefs, int predictor, int scale, int16_t yn1, int16_t yn2, FrameOut& out)
{
	const int c1 = coefs[predictor * 2], c2 = coefs[predictor * 2 + 1];
	out.predictor = predictor; out.scale = scale; out.error = 0;
	std::memset(out.bytes, 0, sizeof out.bytes);
	out.bytes[0] = uint8_t(predictor << 4 | scale);
	int h1 = yn1, h2 = yn2;
	for (int i = 0; i < kFrameSamples; ++i)
	{
		const int want = at + i < count ? x[at + i] : 0;
		const int predicted = (c1 * h1 + c2 * h2 + 1024) >> 11;
		const double step = (double)(1 << scale);
		int nibble = (int)std::lround((want - predicted) / step);
		nibble = std::clamp(nibble, -8, 7);
		//the nibble next to it may come out nearer after the clamp of the decoder
		int best = nibble, bestValue = 0;
		double bestError = 1e30;
		for (int n = std::max(-8, nibble - 1); n <= std::min(7, nibble + 1); ++n)
		{
			const int value = Clamp16(((n * (1 << scale)) * 2048 + 1024 + c1 * h1 + c2 * h2) >> 11);
			const double e = (double)(value - want) * (value - want);
			if (e < bestError) { bestError = e; best = n; bestValue = value; }
		}
		out.error += bestError;
		h2 = h1;
		h1 = bestValue;
		out.bytes[1 + i / 2] |= uint8_t(i & 1 ? (best & 0xF) : (best & 0xF) << 4);
	}
	out.yn1 = (int16_t)h1;
	out.yn2 = (int16_t)h2;
}

} //namespace

void dsp_coefs(const int16_t* pcm, size_t count, int16_t coefs[16])
{
	std::vector<std::pair<double, double>> pairs;
	std::vector<double> weights;
	for (size_t at = 0; at < count; at += kFrameSamples)
	{
		double a1, a2, energy = 0;
		for (int i = 0; i < kFrameSamples && at + i < count; ++i) energy += (double)pcm[at + i] * pcm[at + i];
		if (energy < 1.0 || !FramePredictor(pcm, at, count, a1, a2)) continue;
		pairs.push_back({ a1, a2 });
		weights.push_back(std::sqrt(energy));
	}
	//a spread to start from: none, first order, and the usual pairs of a smooth signal
	std::pair<double, double> centres[kPredictors] = { { 0, 0 }, { 1, 0 }, { 2, -1 }, { 1.5, -0.6 }, { 1.8, -0.85 }, { 0.5, 0 }, { 1.9, -0.95 }, { 1.2, -0.3 } };
	for (int round = 0; round < 24 && !pairs.empty(); ++round)
	{
		double sum1[kPredictors] = {}, sum2[kPredictors] = {}, weight[kPredictors] = {};
		for (size_t i = 0; i < pairs.size(); ++i)
		{
			int best = 0;
			double bestDistance = 1e30;
			for (int k = 0; k < kPredictors; ++k)
			{
				const double d1 = pairs[i].first - centres[k].first, d2 = pairs[i].second - centres[k].second, d = d1 * d1 + d2 * d2;
				if (d < bestDistance) { bestDistance = d; best = k; }
			}
			sum1[best] += pairs[i].first * weights[i];
			sum2[best] += pairs[i].second * weights[i];
			weight[best] += weights[i];
		}
		for (int k = 1; k < kPredictors; ++k) //the first stays "no prediction", for the attacks
			if (weight[k] > 0) centres[k] = { sum1[k] / weight[k], sum2[k] / weight[k] };
	}
	for (int k = 0; k < kPredictors; ++k)
	{
		coefs[k * 2] = Clamp16((int)std::lround(centres[k].first * 2048));
		coefs[k * 2 + 1] = Clamp16((int)std::lround(centres[k].second * 2048));
	}
}

std::vector<uint8_t> dsp_encode(const int16_t* pcm, size_t count, const int16_t coefs[16], size_t loopStart, DspContext& start, DspContext& loop)
{
	const size_t frames = (count + kFrameSamples - 1) / kFrameSamples;
	std::vector<uint8_t> out(frames * kFrameBytes);
	int16_t yn1 = 0, yn2 = 0;
	const size_t loopFrame = loopStart / kFrameSamples;
	for (size_t f = 0; f < frames; ++f)
	{
		if (f == loopFrame) { loop.yn1 = yn1; loop.yn2 = yn2; }
		FrameOut best{}, trial{};
		best.error = 1e300;
		for (int p = 0; p < kPredictors; ++p)
		{
			//the scale the frame's biggest miss of the predictor needs, and the ones next to it
			int most = 0, h1 = yn1, h2 = yn2;
			for (int i = 0; i < kFrameSamples; ++i)
			{
				const size_t at = f * kFrameSamples + i;
				const int want = at < count ? pcm[at] : 0;
				most = std::max(most, std::abs(want - ((coefs[p * 2] * h1 + coefs[p * 2 + 1] * h2 + 1024) >> 11)));
				h2 = h1;
				h1 = want;
			}
			int needed = 0;
			while (needed < kScales - 1 && (7 << needed) < most) ++needed;
			for (int s = std::max(0, needed - 2); s <= std::min(kScales - 1, needed + 1); ++s)
			{
				TryFrame(pcm, f * kFrameSamples, count, coefs, p, s, yn1, yn2, trial);
				if (trial.error < best.error) best = trial;
			}
		}
		std::memcpy(&out[f * kFrameBytes], best.bytes, kFrameBytes);
		if (f == 0) start.predScale = best.bytes[0];
		if (f == loopFrame) loop.predScale = best.bytes[0];
		yn1 = best.yn1;
		yn2 = best.yn2;
	}
	return out;
}

void dsp_decode(const uint8_t* frames, size_t count, const int16_t coefs[16], int16_t* out)
{
	int h1 = 0, h2 = 0;
	for (size_t i = 0; i < count; ++i)
	{
		const uint8_t* frame = frames + (i / kFrameSamples) * kFrameBytes;
		const int predictor = frame[0] >> 4 & 7, scale = frame[0] & 0xF, k = (int)(i % kFrameSamples);
		int nibble = k & 1 ? frame[1 + k / 2] & 0xF : frame[1 + k / 2] >> 4;
		if (nibble >= 8) nibble -= 16;
		const int value = Clamp16(((nibble * (1 << scale)) * 2048 + 1024 + coefs[predictor * 2] * h1 + coefs[predictor * 2 + 1] * h2) >> 11);
		h2 = h1;
		h1 = value;
		out[i] = (int16_t)value;
	}
}

} //namespace ge
