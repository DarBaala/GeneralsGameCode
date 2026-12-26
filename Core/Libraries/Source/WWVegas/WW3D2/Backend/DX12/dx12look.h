#pragma once

// The camera of the picture that gets the new light (DX12Device::Apply_Scene_Look).
struct DX12SceneLook
{
	float PlaneMinX, PlaneMinY, PlaneMaxX, PlaneMaxY;	// view plane at distance 1
	float Near, Far;
	class DX12TextureClass * Fog;	// the fog of war, or null
	float FogU[4], FogV[4];			// place in view space (z away from the camera) to place in that texture
};

static const char * const LookShaderSource = R"HLSL(
cbuffer Look : register(b0)
{
	float4 Plane;		// view plane at distance 1: min x, max y, max x, min y
	float4 Clip;		// near, far, width, height of the picture
	float4 Small;		// size of the half picture, blur step
	float4 FogU;		// place in view space (z away from the camera) to place in the fog of war
	float4 FogV;		// all zero: no fog
};
static const float AMBIENT = 1.4;		// shading where things touch or stand close together
static const float CLARITY = 0.75;		// depth of small things
static const float CONTRAST = 0.40;
static const float SATURATION = 1.24;
static const float SKY = 1.1;			// blue in the shadows
static const float GLOW = 0.08;
static const float EXPOSURE = 1.29;
Texture2D<float4> Scene : register(t0);
Texture2D<float> Depth : register(t1);
Texture2D<float4> Shade : register(t2);
Texture2D<float4> Wide : register(t3);
Texture2D<float> Ground : register(t4);	// the bare ground
Texture2D<float> Solid : register(t5);	// everything but the trees
Texture2D<float4> Fog : register(t6);
SamplerState Smooth : register(s0);
struct VSOut { float4 Position : SV_Position; float2 UV : TEXCOORD0; };
VSOut VSMain(uint id : SV_VertexID)
{
	float2 uv = float2((id << 1) & 2, id & 2);
	VSOut o;
	o.Position = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
	o.UV = uv;
	return o;
}
float Distance(int2 p)
{
	p = clamp(p, int2(0, 0), int2(Clip.zw) - 1);
	float d = Solid.Load(int3(p, 0));
	return Clip.x * Clip.y / (Clip.y - d * (Clip.y - Clip.x));
}
float Tree(int2 p)
{
	p = clamp(p, int2(0, 0), int2(Clip.zw) - 1);
	return abs(Depth.Load(int3(p, 0)) - Solid.Load(int3(p, 0))) > 0.0000003 ? 1.0 : 0.0;
}
float3 Place(int2 p)
{
	float z = Distance(p);
	float2 uv = (float2(p) + 0.5) / Clip.zw;
	return float3(lerp(Plane.x, Plane.z, uv.x), lerp(Plane.y, Plane.w, uv.y), 1.0) * z;
}
// How much the fog of war leaves of the light at this point, 0 to 1.
float Seen(int2 p)
{
	if (!any(FogU))
		return 1.0;
	float4 at = float4(Place(p), 1.0);
	float3 f = Fog.SampleLevel(Smooth, float2(dot(at, FogU), dot(at, FogV)), 0).rgb;
	return max(f.r, max(f.g, f.b));
}
// The picture as it would be without the fog. What the fog does not cover, like smoke, stays within the range.
float3 Clear(float3 c, float seen, out float fog)
{
	fog = clamp(max(seen, max(c.r, max(c.g, c.b))), 0.05, 1.0);
	return c / fog;
}
static const float RADIUS = 34.0;
static const int COUNT = 22;
// Half size: how open every point is (x), distance (y), whether leaves are there (z). Leaves neither get nor throw this
// shading: they are so small that it would flicker with every move of the camera.
float4 PSShade(VSOut i) : SV_Target
{
	int2 h = int2(i.Position.xy);
	int2 p = h * 2;
	float leaves = max(max(Tree(p), Tree(p + int2(1, 0))), max(Tree(p + int2(0, 1)), Tree(p + int2(1, 1))));
	float3 c = Place(p);
	if (c.z > Clip.y * 0.98)
		return float4(1.0, c.z, leaves, 1.0);
	float3 l = Place(p - int2(2, 0)), r = Place(p + int2(2, 0));
	float3 t = Place(p - int2(0, 2)), b = Place(p + int2(0, 2));
	float3 dx = abs(l.z - c.z) < abs(r.z - c.z) ? c - l : r - c;
	float3 dy = abs(t.z - c.z) < abs(b.z - c.z) ? c - t : b - c;
	float3 n = normalize(cross(dy, dx));
	if (dot(n, c) > 0.0)
		n = -n;
	// A 4 x 4 pattern, averaged away by the final pass.
	static const float order[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
	float turn = (order[(h.x & 3) + (h.y & 3) * 4] + 0.5) / 16.0;
	float pixels = RADIUS / c.z * Clip.z / (Plane.z - Plane.x);
	float sum = 0.0;
	for (int k = 0; k < COUNT; ++k)
	{
		float a = (k + turn) / COUNT;
		float angle = a * 6.2831853 * 7.0 + turn * 6.2831853;
		float2 o = float2(cos(angle), sin(angle)) * a * pixels;
		float3 v = Place(p + int2(o)) - c;
		float vv = dot(v, v);
		float f = saturate(1.0 - vv / (RADIUS * RADIUS));
		sum += f * f * max(0.0, dot(v, n) - 0.35 - 0.002 * c.z) / (sqrt(vv) + 0.6);
	}
	float open = saturate(1.0 - 2.6 * sum / COUNT);
	// Wire fences and the like: no plane to stand on, so no shading.
	float torn = max(min(abs(l.z - c.z), abs(r.z - c.z)), min(abs(t.z - c.z), abs(b.z - c.z)));
	open = lerp(open, 1.0, saturate((torn - 1.0) * 0.5));
	return float4(open, c.z, leaves, 1.0);
}
float4 PSWide(VSOut i) : SV_Target
{
	float3 s = 0.0;
	for (int y = 0; y < 4; ++y)
		for (int x = 0; x < 4; ++x)
		{
			float2 uv = i.UV + (float2(x, y) - 1.5) * Small.zw;
			float fog;
			s += Clear(Scene.SampleLevel(Smooth, uv, 0).rgb, Seen(int2(uv * Clip.zw)), fog);
		}
	return float4(s / 16.0, 1.0);
}
float4 PSBlur(VSOut i) : SV_Target
{
	float4 s = 0.0;
	float total = 0.0;
	for (int k = -12; k <= 12; ++k)
	{
		float w = exp(-k * k / 60.0);
		s += Wide.SampleLevel(Smooth, i.UV + k * Small.zw, 0) * w;
		total += w;
	}
	return s / total;
}
float Luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
float4 PSFinal(VSOut i) : SV_Target
{
	int2 p = int2(i.Position.xy);
	float4 source = Scene.Load(int3(p, 0));
	float3 c = source.rgb;
	float z = Distance(p);
	float open = 0.0;
	float leaves = 0.0;
	float total = 0.0001;
	int2 h = (p - 3) >> 1;
	for (int y = 0; y < 4; ++y)
		for (int x = 0; x < 4; ++x)
		{
			int2 q = clamp(h + int2(x, y), int2(0, 0), int2(Small.xy) - 1);
			float3 a = Shade.Load(int3(q, 0)).xyz;
			leaves = max(leaves, a.z);
			float w = 1.0 / (0.02 + abs(a.y - z) / z * 40.0);
			open += a.x * w;
			total += w;
		}
	open /= total;
	// The edges of leaves are smoothed, else they flicker while the camera zooms.
	float tree = 0.0;
	[branch]
	if (leaves > 0.0)
	{
		float3 sum = 0.0;
		for (int v = -1; v <= 1; ++v)
			for (int u = -1; u <= 1; ++u)
			{
				int2 q = clamp(p + int2(u, v), int2(0, 0), int2(Clip.zw) - 1);
				float w = (2 - abs(u)) * (2 - abs(v)) / 16.0;
				sum += Scene.Load(int3(q, 0)).rgb * w;
				tree += Tree(q) * w;
			}
		c = lerp(c, sum, saturate(tree * 4.0) * lerp(1.0, 0.3, smoothstep(0.8, 1.0, tree)));
		open = lerp(open, 1.0, tree);
	}
	// The light works on the picture without the fog of war, and the fog comes back as it was at the end.
	float fog;
	c = Clear(c, Seen(p), fog);
	float3 wide = Wide.SampleLevel(Smooth, i.UV, 0).rgb;
	float before = Luma(c);
	float around = Luma(wide);
	// What stands on the ground gets a softer light: open shadows, no extra edges.
	float thing = abs(Solid.Load(int3(p, 0)) - Ground.Load(int3(p, 0))) > 0.0000003 ? 1.0 : 0.0;
	thing = lerp(thing, 1.0, tree);
	c *= pow(max(open, 0.02), AMBIENT * lerp(1.0, 0.45, thing));
	c *= lerp(EXPOSURE, 1.04, thing);
	float l = Luma(c);
	float d = before - around;
	// Large dark areas come closer to the bright ones, small things get more depth.
	float even = pow(0.50 / clamp(around, 0.15, 0.85), 0.40);
	float m = saturate(l * even + CLARITY * d / (1.0 + 3.0 * abs(d)));
	m = lerp(m, m * m * (3.0 - 2.0 * m), CONTRAST);
	m = lerp(m, pow(saturate(l), 0.86), thing);
	float top = max(c.r, max(c.g, c.b));
	float spread = top - min(c.r, min(c.g, c.b));
	float factor = clamp(m / max(l, 0.004), 0.45, 2.0);
	// Strong colors (the colors of the players) never get darker and keep their hue.
	float strong = saturate((spread / max(top, 0.01) - 0.72) * 6.0) * (1.0 - tree);
	factor = lerp(factor, max(factor, 1.0), strong);
	c *= factor;
	l = Luma(c);
	c = max(0.0, lerp(l.xxx, c, lerp(SATURATION, 1.10, thing) * (1.0 - 0.35 * smoothstep(0.5, 0.95, l))));
	// Plants stand out from the sand, shadows take the color of the sky, light stays clean.
	float plant = saturate((c.g - max(c.r * 0.94, c.b * 1.2)) * 9.0) * (1.0 - smoothstep(0.42, 0.65, l));
	plant = lerp(plant, saturate((c.g / max(max(c.r, c.b), 0.02) - 0.9) * 1.5) * 0.1, tree);
	c *= lerp(1.0, float3(0.84, 1.20, 0.72), plant);
	c *= lerp(1.0, lerp(float3(0.86, 0.98, 1.24), float3(1.00, 1.00, 1.05), smoothstep(0.08, 0.5, l)), SKY * (1.0 - strong) * lerp(1.0, 0.35, thing));
	float3 glow = wide * wide * GLOW * (1.0 - thing);
	c = 1.0 - (1.0 - saturate(c)) * (1.0 - saturate(glow));
	return float4(c * fog, source.a);
}
)HLSL";
