// Noise of the modern look (included by modern.frag): whole-number hashes, smooth noise,
// grain at every distance, the lawn's blades, rain rings. No screen differences in here:
// those are taken once at the top of main (research 61).
// Smooth noise over the ground, 0..1: where the puddles are.
// A number 0..1 for a place, worked out with whole numbers (the place to a 64th): the same
// on every graphics card and at any distance from the world's origin. (fract(sin(x) * 43758)
// was here until research 63: it runs out of digits for large x and is not the same
// everywhere. All callers pass whole-numbered places plus fixed offsets.)
float hash(vec2 p)
{
    uvec2 q = uvec2(ivec2(floor(p * 64.0 + 0.5))); // (to a 64th: a last digit that differs between cards does not change the number)
    uint h = q.x * 0x9E3779B1u ^ (q.y * 0x85EBCA77u + 0x27D4EB2Fu);
    h ^= h >> 15u; h *= 0x2C1B3C6Du; h ^= h >> 12u; h *= 0x297A2D39u; h ^= h >> 15u;
    return float(h >> 8u) * (1.0 / 16777216.0);
}
float patches(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}

// Distance to the nearest of points scattered one per unit square: stones, pores.
float cell(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    float d = 4.0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            vec2 g = vec2(float(x), float(y));
            vec2 r = g + vec2(hash(i + g), hash(i + g + 19.7)) - f;
            d = min(d, dot(r, r));
        }
    return sqrt(d);
}

// Grain for the ground that looks the same at every distance: noise in sizes a factor 2.5
// apart, of which only those count whose grains are a few screen pixels across at this
// place (px = metres per pixel). Close up that is millimetres, far off decimetres; one
// size fades in as the next fades out. About -0.5..0.5.
float pixgrain(vec2 p, float px)
{
    float sum = 0.0, f = 160.0;
    for (int i = 0; i < 8; i++) {
        float size = 1.0 / (f * px); // pixels per grain
        float w = smoothstep(1.1, 2.0, size) * (1.0 - smoothstep(3.5, 7.0, size));
        if (w > 0.0) {
            float a = 0.6 + float(i) * 1.1; // each size turned another way: the noise's own square grid must not show
            vec2 q = vec2(p.x * cos(a) - p.y * sin(a), p.x * sin(a) + p.y * cos(a)) * f + float(i) * 17.3;
            sum += (0.6 * patches(q) + 0.4 * patches(q.yx * 1.7 + 5.0) - 0.5) * w;
        }
        f /= 2.5;
    }
    return sum;
}

// Four numbers 0..1 for a square of lawn, from its whole-numbered place. (Worked out with
// whole numbers: a sine-based hash runs out of digits far from the world's origin at
// centimetre sizes, which is why the first grass blades did not show.)
vec4 blade_hash(ivec2 p)
{
    uvec4 v = uvec4(uint(p.x), uint(p.y), uint(p.x) ^ 0x9E3779B9u, uint(p.y) + 0x7F4A7C15u);
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.w; v.y += v.z * v.x; v.z += v.x * v.y; v.w += v.y * v.z;
    v ^= v >> 16u;
    v.x += v.y * v.w; v.y += v.z * v.x; v.z += v.x * v.y; v.w += v.y * v.z;
    v ^= v >> 16u;
    return vec4(v & 0xFFFFu) / 65535.0;
}

// Rain on standing water: the rings each drop sends out. Returns the slope they give the
// surface at a place (metres) and time. Drops fall in cells of three sizes, one drop at
// a time per cell; a ring widens, flattens and is gone before it would leave its cell.
float rhash(vec2 p) { return hash(p + 101.0); }
vec2 rain_rings(vec2 p, float t)
{
    vec2 s = vec2(0.0);
    for (int layer = 0; layer < 3; layer++) {
        vec2 q = p * (1.3 + 0.55 * float(layer)) + float(layer) * 17.3;
        vec2 cell = floor(q), f = q - cell;
        float h = rhash(cell + float(layer) * 7.1);
        float life = t * (0.75 + 0.5 * rhash(cell + 3.3)) + h * 9.0;
        float age = fract(life);
        // each new drop of a cell falls somewhere else in its middle
        vec2 centre = 0.5 + 0.16 * (vec2(rhash(cell + floor(life) * 1.7), rhash(cell + floor(life) * 2.9 + 5.0)) - 0.5);
        vec2 d = f - centre;
        float r = length(d), w = (r - age * 0.4) * 30.0;
        s += d / max(r, 1e-3) * sin(w) * exp(-w * w * 0.12) * (1.0 - age) * (1.0 - age);
    }
    return s;
}
