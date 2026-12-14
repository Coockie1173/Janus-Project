wiikit-program 17 6962 8894
#version 450 core
// XF memory comes from a storage buffer the renderer only ever appends to
// (video.cpp): what a draw needs of it is three blocks there, at the word
// offsets in u_off: x the position/texture matrices (XF 0x000-0x0FF) with
// the normal matrices (0x400-0x45F) after them, y the post-transform
// matrices and the lights (0x500-0x67F), z the registers (0x1000-0x1057).
// (w is the fragment shader's block.) A uniform block rewritten or bound
// anew between draws had the GPU copy it for each draw.
layout(std430, binding = 0) readonly buffer Ring { uint ring[]; };
uniform ivec4 u_off;
uint XU(uint a) {
    if (a < 0x100u) return ring[uint(u_off.x) + a];
    if (a < 0x500u) return ring[uint(u_off.x) + a - 0x300u];
    if (a < 0x1000u) return ring[uint(u_off.y) + a - 0x500u];
    return ring[uint(u_off.z) + a - 0x1000u];
}
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_nrm;
layout(location = 2) in vec3 a_bin;
layout(location = 3) in vec3 a_tan;
layout(location = 4) in vec4 a_col0;
layout(location = 5) in vec4 a_col1;
layout(location = 6) in vec4 a_tc01;
layout(location = 7) in vec4 a_tc23;
layout(location = 8) in vec4 a_tc45;
layout(location = 9) in vec4 a_tc67;
layout(location = 10) in uvec4 a_mtx0;
layout(location = 11) in uvec4 a_mtx1;
layout(location = 12) in uvec4 a_mtx2;
out vec4 v_col0;
out vec4 v_col1;
out vec3 v_tc[8];
float X(uint a) { return uintBitsToFloat(XU(a)); }
vec4 R(uint a) { return vec4(X(a), X(a + 1u), X(a + 2u), X(a + 3u)); }
vec3 R3(uint a) { return vec3(X(a), X(a + 1u), X(a + 2u)); }
vec4 C(uint a) {
    uint c = XU(a);
    return vec4(float(c >> 24), float((c >> 16) & 255u), float((c >> 8) & 255u), float(c & 255u)) / 255.0;
}
// light i (XF 0x600 + 16 i): colour at +3, cos attenuation +4, distance
// attenuation +7, position +10, direction +13
vec4 light(uint i, uint attn_fn, uint diff_fn, vec3 pos, vec3 nrm) {
    uint L = 0x600u + i * 16u;
    vec3 lpos = R3(L + 10u), ldir = R3(L + 13u), cosatt = R3(L + 4u), distatt = R3(L + 7u);
    vec3 t = lpos - pos;
    vec3 ld = dot(t, t) > 0.0 ? normalize(t) : nrm;
    float attn = 1.0;
    if (attn_fn == 3u) {                                  // spot
        float d2 = dot(t, t), d = sqrt(d2);
        attn = max(0.0, dot(ld, ldir));
        attn = max(0.0, cosatt.x + cosatt.y * attn + cosatt.z * attn * attn) / dot(distatt, vec3(1.0, d, d2));
    } else if (attn_fn == 1u) {                           // specular
        attn = dot(nrm, ld) >= 0.0 ? max(0.0, dot(nrm, ldir)) : 0.0;
        vec3 da = diff_fn == 0u ? distatt : normalize(distatt);
        attn = max(0.0, dot(cosatt, vec3(1.0, attn, attn * attn))) / dot(da, vec3(1.0, attn, attn * attn));
    }
    float df = diff_fn == 0u ? 1.0 : diff_fn == 1u ? dot(ld, nrm) : max(0.0, dot(ld, nrm));
    return attn * df * C(L + 3u);
}
void main() {
    vec4 p = vec4(a_pos, 1.0);
    uint pm = a_mtx0.x * 4u;
    vec3 pos = vec3(dot(R(pm), p), dot(R(pm + 4u), p), dot(R(pm + 8u), p));
    uint nm = 0x400u + (a_mtx0.x & 31u) * 3u;
    vec3 nrm = vec3(dot(R3(nm), a_nrm), dot(R3(nm + 3u), a_nrm), dot(R3(nm + 6u), a_nrm));
    if (dot(nrm, nrm) > 0.0) nrm = normalize(nrm);
    vec4 clip;
    float p0 = X(0x1020u), p1 = X(0x1021u), p2 = X(0x1022u), p3 = X(0x1023u), p4 = X(0x1024u), p5 = X(0x1025u);
    if (XU(0x1026u) == 0u) clip = vec4(p0 * pos.x + p1 * pos.z, p2 * pos.y + p3 * pos.z, p4 * pos.z + p5, -pos.z);
    else clip = vec4(p0 * pos.x + p1, p2 * pos.y + p3, p4 * pos.z + p5, 1.0);
    // GX clip z runs from -w (near) to 0 (far); the viewport maps it to
    // farZ + zRange * z / w, in units of 2^24
    clip.z = clip.w * (X(0x101Fu) / 16777216.0) + clip.z * (X(0x101Cu) / 16777216.0);
    // the EFB is stored top row first: a negative viewport height (the usual
    // one) means no flip here
    if (X(0x101Au) < 0.0) clip.x = -clip.x;
    if (X(0x101Bu) < 0.0) clip.y = -clip.y;
    gl_Position = clip;
    {
        vec4 vc = a_col0, mreg = C(0x100Cu), areg = C(0x100Au);
        vec4 mat = vec4(vc.rgb, vc.a);
        v_col0 = mat;
    }
    v_col1 = v_col0;
    {
        vec4 s = vec4(a_tc01.xy, 1.0, 1.0);
        s.z = 1.0;
        vec3 t;
        uint m = a_mtx0.y * 4u;
        t = vec3(dot(R(m), s), dot(R(m + 4u), s), 1.0);
        uint pm = 0x500u + (XU(0x1050u) & 63u) * 4u;
        vec4 t4 = vec4(t, 1.0);
        t = vec3(dot(R(pm), t4), dot(R(pm + 4u), t4), dot(R(pm + 8u), t4));
        v_tc[0] = t;
    }
    {
        vec4 s = vec4(a_tc01.xy, 1.0, 1.0);
        s.z = 1.0;
        vec3 t;
        uint m = a_mtx0.z * 4u;
        t = vec3(dot(R(m), s), dot(R(m + 4u), s), 1.0);
        uint pm = 0x500u + (XU(0x1051u) & 63u) * 4u;
        vec4 t4 = vec4(t, 1.0);
        t = vec3(dot(R(pm), t4), dot(R(pm + 4u), t4), dot(R(pm + 8u), t4));
        v_tc[1] = t;
    }
    {
        vec4 s = vec4(a_tc01.xy, 1.0, 1.0);
        s.z = 1.0;
        vec3 t;
        uint m = a_mtx0.w * 4u;
        t = vec3(dot(R(m), s), dot(R(m + 4u), s), 1.0);
        uint pm = 0x500u + (XU(0x1052u) & 63u) * 4u;
        vec4 t4 = vec4(t, 1.0);
        t = vec3(dot(R(pm), t4), dot(R(pm + 4u), t4), dot(R(pm + 8u), t4));
        v_tc[2] = t;
    }
    {
        vec4 s = vec4(a_tc01.xy, 1.0, 1.0);
        s.z = 1.0;
        vec3 t;
        uint m = a_mtx1.x * 4u;
        t = vec3(dot(R(m), s), dot(R(m + 4u), s), 1.0);
        uint pm = 0x500u + (XU(0x1053u) & 63u) * 4u;
        vec4 t4 = vec4(t, 1.0);
        t = vec3(dot(R(pm), t4), dot(R(pm + 4u), t4), dot(R(pm + 8u), t4));
        v_tc[3] = t;
    }
    {
        vec4 s = vec4(a_tc01.xy, 1.0, 1.0);
        s.z = 1.0;
        vec3 t;
        uint m = a_mtx1.y * 4u;
        t = vec3(dot(R(m), s), dot(R(m + 4u), s), 1.0);
        uint pm = 0x500u + (XU(0x1054u) & 63u) * 4u;
        vec4 t4 = vec4(t, 1.0);
        t = vec3(dot(R(pm), t4), dot(R(pm + 4u), t4), dot(R(pm + 8u), t4));
        v_tc[4] = t;
    }
    {
        vec4 s = vec4(a_tc01.xy, 1.0, 1.0);
        s.z = 1.0;
        vec3 t;
        uint m = a_mtx1.z * 4u;
        t = vec3(dot(R(m), s), dot(R(m + 4u), s), 1.0);
        uint pm = 0x500u + (XU(0x1055u) & 63u) * 4u;
        vec4 t4 = vec4(t, 1.0);
        t = vec3(dot(R(pm), t4), dot(R(pm + 4u), t4), dot(R(pm + 8u), t4));
        v_tc[5] = t;
    }
    {
        vec4 s = vec4(a_tc01.xy, 1.0, 1.0);
        s.z = 1.0;
        vec3 t;
        uint m = a_mtx1.w * 4u;
        t = vec3(dot(R(m), s), dot(R(m + 4u), s), 1.0);
        uint pm = 0x500u + (XU(0x1056u) & 63u) * 4u;
        vec4 t4 = vec4(t, 1.0);
        t = vec3(dot(R(pm), t4), dot(R(pm + 4u), t4), dot(R(pm + 8u), t4));
        v_tc[6] = t;
    }
    {
        vec4 s = vec4(a_tc01.xy, 1.0, 1.0);
        s.z = 1.0;
        vec3 t;
        uint m = a_mtx2.x * 4u;
        t = vec3(dot(R(m), s), dot(R(m + 4u), s), 1.0);
        uint pm = 0x500u + (XU(0x1057u) & 63u) * 4u;
        vec4 t4 = vec4(t, 1.0);
        t = vec3(dot(R(pm), t4), dot(R(pm + 4u), t4), dot(R(pm + 8u), t4));
        v_tc[7] = t;
    }
}
#version 450 core
// the stage's values: a record in the same buffer (video.cpp, PSUniforms), u_off.w its index
struct PSData {
    ivec4 reg[4];         // PREV, C0, C1, C2 as set by the game
    ivec4 konst[4];
    ivec4 alpha;          // alpha test references, destination alpha value
    vec4 texdim[8];       // xy: 1 / (map size * 128); zw: texcoord scale * 128
    ivec4 indscale[4];    // indirect stage: coordinate shift s, t
    ivec4 indmtx[6];      // indirect matrices, two rows each: (a, b, c, shift)
    vec4 fogf;            // fog A, C, range centre x, viewport half width
    ivec4 fogi;           // fog B magnitude, B shift, colour RGB8; Z texture bias
    vec4 fogk[3];         // fog range adjustment k[0..9]
};
layout(std430, binding = 1) readonly buffer PSRing { PSData ps_ring[]; };
uniform ivec4 u_off;
#define u_reg ps_ring[u_off.w].reg
#define u_konst ps_ring[u_off.w].konst
#define u_alpha ps_ring[u_off.w].alpha
#define u_texdim ps_ring[u_off.w].texdim
#define u_indscale ps_ring[u_off.w].indscale
#define u_indmtx ps_ring[u_off.w].indmtx
#define u_fogf ps_ring[u_off.w].fogf
#define u_fogi ps_ring[u_off.w].fogi
#define u_fogk ps_ring[u_off.w].fogk
layout(binding = 0) uniform sampler2D s0;
layout(binding = 1) uniform sampler2D s1;
layout(binding = 2) uniform sampler2D s2;
layout(binding = 3) uniform sampler2D s3;
layout(binding = 4) uniform sampler2D s4;
layout(binding = 5) uniform sampler2D s5;
layout(binding = 6) uniform sampler2D s6;
layout(binding = 7) uniform sampler2D s7;
in vec4 v_col0;
in vec4 v_col1;
in vec3 v_tc[8];
layout(location = 0, index = 0) out vec4 o_col;
layout(location = 0, index = 1) out vec4 o_blend;
ivec4 S(sampler2D s, int map, ivec2 c) {
    // c is in texels * 128; half a unit in, a sample that sits exactly on a
    // texel's edge (common under indirect offsets) picks the texel the
    // hardware's floor would, whatever the float rounding
    return ivec4(round(texture(s, (vec2(c) + 0.5) * u_texdim[map].xy) * 255.0));
}
int idot(ivec3 a, ivec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
void main() {
    ivec4 prev = u_reg[0], c0 = u_reg[1], c1 = u_reg[2], c2 = u_reg[3];
    ivec4 col0 = ivec4(round(v_col0 * 255.0)), col1 = ivec4(round(v_col1 * 255.0));
    int alphabump = 0;
    ivec2 tevcoord = ivec2(0), wrapped;
    ivec4 tex, ras, konst;
    ivec2 uv0 = ivec2(round((v_tc[0].z == 0.0 ? v_tc[0].xy : v_tc[0].xy / v_tc[0].z) * u_texdim[0].zw));
    ivec2 uv1 = ivec2(round((v_tc[1].z == 0.0 ? v_tc[1].xy : v_tc[1].xy / v_tc[1].z) * u_texdim[1].zw));
    ivec2 uv2 = ivec2(round((v_tc[2].z == 0.0 ? v_tc[2].xy : v_tc[2].xy / v_tc[2].z) * u_texdim[2].zw));
    ivec2 uv3 = ivec2(round((v_tc[3].z == 0.0 ? v_tc[3].xy : v_tc[3].xy / v_tc[3].z) * u_texdim[3].zw));
    ivec2 uv4 = ivec2(round((v_tc[4].z == 0.0 ? v_tc[4].xy : v_tc[4].xy / v_tc[4].z) * u_texdim[4].zw));
    ivec2 uv5 = ivec2(round((v_tc[5].z == 0.0 ? v_tc[5].xy : v_tc[5].xy / v_tc[5].z) * u_texdim[5].zw));
    ivec2 uv6 = ivec2(round((v_tc[6].z == 0.0 ? v_tc[6].xy : v_tc[6].xy / v_tc[6].z) * u_texdim[6].zw));
    ivec2 uv7 = ivec2(round((v_tc[7].z == 0.0 ? v_tc[7].xy : v_tc[7].xy / v_tc[7].z) * u_texdim[7].zw));
    // stage 0
    {
        tevcoord = uv0;
        tex = S(s0, 0, tevcoord).rgba;
        ras = ivec4(0);
        konst = ivec4(u_konst[0].rgb, 255);
        ivec4 ta = ivec4(ivec3(0), 0) & 255;
        ivec4 tb = ivec4(c0.rgb, 0) & 255;
        ivec4 tc = ivec4(tex.rgb, 0) & 255;
        ivec4 td = ivec4(ivec3(0), c0.a);
        ivec3 rc = (((td.rgb) << 0) + ((((ta.rgb << 8) + (tb.rgb - ta.rgb) * (tc.rgb + (tc.rgb >> 7))) << 0) + 128 >> 8));
        rc = clamp(rc, ivec3(0), ivec3(255));
        int ra = (((td.a) << 0) + ((((ta.a << 8) + (tb.a - ta.a) * (tc.a + (tc.a >> 7))) << 0) + 128 >> 8));
        ra = clamp(ra, int(0), int(255));
        prev.rgb = rc;
        prev.a = ra;
    }
    // stage 1
    {
        tevcoord = uv1;
        tex = S(s0, 0, tevcoord).rgba;
        ras = ivec4(0);
        konst = ivec4(u_konst[1].rgb, u_konst[1].a);
        ivec4 ta = ivec4(ivec3(0), 0) & 255;
        ivec4 tb = ivec4(c0.rgb, 0) & 255;
        ivec4 tc = ivec4(tex.rgb, 0) & 255;
        ivec4 td = ivec4(prev.rgb, prev.a);
        ivec3 rc = (((td.rgb) << 0) + ((((ta.rgb << 8) + (tb.rgb - ta.rgb) * (tc.rgb + (tc.rgb >> 7))) << 0) + 128 >> 8));
        rc = clamp(rc, ivec3(0), ivec3(255));
        int ra = (((td.a) << 0) + ((((ta.a << 8) + (tb.a - ta.a) * (tc.a + (tc.a >> 7))) << 0) + 128 >> 8));
        ra = clamp(ra, int(0), int(255));
        prev.rgb = rc;
        prev.a = ra;
    }
    // stage 2
    {
        tevcoord = uv2;
        tex = S(s0, 0, tevcoord).rgba;
        ras = ivec4(0);
        konst = ivec4(ivec3(64), 255);
        ivec4 ta = ivec4(ivec3(0), 0) & 255;
        ivec4 tb = ivec4(c0.rgb, 0) & 255;
        ivec4 tc = ivec4(tex.rgb, 0) & 255;
        ivec4 td = ivec4(prev.rgb, prev.a);
        ivec3 rc = (((td.rgb) << 0) + ((((ta.rgb << 8) + (tb.rgb - ta.rgb) * (tc.rgb + (tc.rgb >> 7))) << 0) + 128 >> 8));
        rc = clamp(rc, ivec3(0), ivec3(255));
        int ra = (((td.a) << 0) + ((((ta.a << 8) + (tb.a - ta.a) * (tc.a + (tc.a >> 7))) << 0) + 128 >> 8));
        ra = clamp(ra, int(0), int(255));
        prev.rgb = rc;
        prev.a = ra;
    }
    // stage 3
    {
        tevcoord = uv3;
        tex = S(s0, 0, tevcoord).rgba;
        ras = ivec4(0);
        konst = ivec4(u_konst[2].rgb, 255);
        ivec4 ta = ivec4(ivec3(0), 0) & 255;
        ivec4 tb = ivec4(c0.rgb, 0) & 255;
        ivec4 tc = ivec4(tex.rgb, 0) & 255;
        ivec4 td = ivec4(prev.rgb, prev.a);
        ivec3 rc = (((td.rgb) << 0) + ((((ta.rgb << 8) + (tb.rgb - ta.rgb) * (tc.rgb + (tc.rgb >> 7))) << 0) + 128 >> 8));
        rc = clamp(rc, ivec3(0), ivec3(255));
        int ra = (((td.a) << 0) + ((((ta.a << 8) + (tb.a - ta.a) * (tc.a + (tc.a >> 7))) << 0) + 128 >> 8));
        ra = clamp(ra, int(0), int(255));
        prev.rgb = rc;
        prev.a = ra;
    }
    // stage 4
    {
        tevcoord = uv4;
        tex = S(s0, 0, tevcoord).rgba;
        ras = ivec4(0);
        konst = ivec4(ivec3(64), 255);
        ivec4 ta = ivec4(ivec3(0), 0) & 255;
        ivec4 tb = ivec4(c0.rgb, 0) & 255;
        ivec4 tc = ivec4(tex.rgb, 0) & 255;
        ivec4 td = ivec4(prev.rgb, prev.a);
        ivec3 rc = (((td.rgb) << 0) + ((((ta.rgb << 8) + (tb.rgb - ta.rgb) * (tc.rgb + (tc.rgb >> 7))) << 0) + 128 >> 8));
        rc = clamp(rc, ivec3(0), ivec3(255));
        int ra = (((td.a) << 0) + ((((ta.a << 8) + (tb.a - ta.a) * (tc.a + (tc.a >> 7))) << 0) + 128 >> 8));
        ra = clamp(ra, int(0), int(255));
        prev.rgb = rc;
        prev.a = ra;
    }
    // stage 5
    {
        tevcoord = uv5;
        tex = S(s0, 0, tevcoord).rgba;
        ras = ivec4(0);
        konst = ivec4(ivec3(64), 255);
        ivec4 ta = ivec4(ivec3(0), 0) & 255;
        ivec4 tb = ivec4(c0.rgb, 0) & 255;
        ivec4 tc = ivec4(tex.rgb, 0) & 255;
        ivec4 td = ivec4(prev.rgb, prev.a);
        ivec3 rc = (((td.rgb) << 0) + ((((ta.rgb << 8) + (tb.rgb - ta.rgb) * (tc.rgb + (tc.rgb >> 7))) << 0) + 128 >> 8));
        rc = clamp(rc, ivec3(0), ivec3(255));
        int ra = (((td.a) << 0) + ((((ta.a << 8) + (tb.a - ta.a) * (tc.a + (tc.a >> 7))) << 0) + 128 >> 8));
        ra = clamp(ra, int(0), int(255));
        prev.rgb = rc;
        prev.a = ra;
    }
    // stage 6
    {
        tevcoord = uv6;
        tex = S(s0, 0, tevcoord).rgba;
        ras = ivec4(0);
        konst = ivec4(ivec3(64), 255);
        ivec4 ta = ivec4(ivec3(0), 0) & 255;
        ivec4 tb = ivec4(c0.rgb, 0) & 255;
        ivec4 tc = ivec4(tex.rgb, 0) & 255;
        ivec4 td = ivec4(prev.rgb, prev.a);
        ivec3 rc = (((td.rgb) << 0) + ((((ta.rgb << 8) + (tb.rgb - ta.rgb) * (tc.rgb + (tc.rgb >> 7))) << 0) + 128 >> 8));
        rc = clamp(rc, ivec3(0), ivec3(255));
        int ra = (((td.a) << 0) + ((((ta.a << 8) + (tb.a - ta.a) * (tc.a + (tc.a >> 7))) << 0) + 128 >> 8));
        ra = clamp(ra, int(0), int(255));
        prev.rgb = rc;
        prev.a = ra;
    }
    // stage 7
    {
        tevcoord = uv7;
        tex = S(s0, 0, tevcoord).rgba;
        ras = ivec4(0);
        konst = ivec4(ivec3(64), 255);
        ivec4 ta = ivec4(ivec3(0), 0) & 255;
        ivec4 tb = ivec4(c0.rgb, 0) & 255;
        ivec4 tc = ivec4(tex.rgb, 0) & 255;
        ivec4 td = ivec4(prev.rgb, prev.a);
        ivec3 rc = (((td.rgb) << 0) + ((((ta.rgb << 8) + (tb.rgb - ta.rgb) * (tc.rgb + (tc.rgb >> 7))) << 0) + 128 >> 8));
        rc = clamp(rc, ivec3(0), ivec3(255));
        int ra = (((td.a) << 0) + ((((ta.a << 8) + (tb.a - ta.a) * (tc.a + (tc.a >> 7))) << 0) + 128 >> 8));
        ra = clamp(ra, int(0), int(255));
        prev.rgb = rc;
        prev.a = ra;
    }
    ivec4 fin = prev & 255;
    int a = fin.a;
    if (!((a > u_alpha.x) && (a > u_alpha.y))) discard;
    o_blend = vec4(fin) / 255.0;
    o_col = o_blend;
}
