// Original fixed-point projection and tile-occupancy computation. Does not draw via RSX.
_Static_assert(sizeof(unsigned)==4 && sizeof(long long)==8,"requires 32/64-bit integer types");
unsigned nova_simulate(unsigned seed) {
    const long long tx=((long long)seed-17003)*6217;
    const long long ty=((long long)seed-9231)*4657;
    unsigned long long tiles[4]={0,0,0,0};
    unsigned score=seed,visible=0;
    for (unsigned point=0;point<193;point++) {
        seed=seed*1664525u+1013904223u;
        const int x=(int)((seed>>5)&1023)-512;
        const int y=(int)((seed>>15)&511)-256;
        const unsigned depth=64+((seed>>22)&1023);
        const long long denominator=(long long)depth*65536;
        const long long sx=((x*65536ll+tx)*512)/denominator;
        const long long sy=((y*65536ll+ty)*384)/denominator;
        if(sx < -512 || sx >= 512 || sy < -384 || sy >=384) continue;
        const unsigned ix=(unsigned)(sx+512), iy=(unsigned)(sy+384);
        tiles[iy/192]|=1ull<<((ix/16+iy/48)&63);
        score=score*33u + ix*17u+iy+depth;
        ++visible;
    }
    for(unsigned i=0;i<4;i++) score += (unsigned)tiles[i] ^ (unsigned)(tiles[i]>>32);
    return (score^visible)&0x7fffffffu;
}
