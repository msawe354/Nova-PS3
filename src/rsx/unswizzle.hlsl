// One power-of-two RSX A8R8G8B8 texture, no mipmaps.
// Source bytes A R G B, output bytes R G B A on little-endian hosts.
Buffer<uint> source : register(t0);
RWBuffer<uint> pixels : register(u0);
cbuffer Shape : register(b0) { uint width; uint height; };

[numthreads(8,8,1)]
void main(uint3 pos : SV_DispatchThreadID) {
    if (pos.x >= width || pos.y >= height) return;
    uint index = 0, bit = 1;
    for (uint mask = 1; mask < max(width,height); mask <<= 1) {
        if (mask < width) {
            if (pos.x & mask) index |= bit;
            bit <<= 1;
        }
        if (mask < height) {
            if (pos.y & mask) index |= bit;
            bit <<= 1;
        }
    }
    uint argb = source[index];
    pixels[pos.y * width + pos.x] = (argb >> 8) | (argb << 24);
}
