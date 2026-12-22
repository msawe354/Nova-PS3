// Original freestanding 2D simulation. No SDK, firmware, media, libraries or assets.
_Static_assert(sizeof(unsigned)==4,"fixture requires 32-bit unsigned");
unsigned nova_simulate(unsigned seed) {
    int x=17,y=12,dx=1,dy=-1;
    unsigned bins[8]={0}, hits=0, digest=17;
    for (unsigned step=0;step<257;step++) {
        seed=seed*1664525u+1013904223u;
        if ((seed>>28)==0) dx=-dx;
        if ((seed>>28)==1) dy=-dy;
        x+=dx; y+=dy;
        if (x<=0 || x>=31) {dx=-dx;hits++;}
        if (y<=0 || y>=23) {dy=-dy;hits++;}
        // Clamp to keep bounds explicit when the next tick changes direction at an edge.
        if (x<0) x=0;
        if (x>31) x=31;
        if (y<0) y=0;
        if (y>23) y=23;
        const unsigned i=(unsigned)(x+y)&7;
        bins[i]+=((unsigned)x<<4) ^ (unsigned)y ^ (seed>>24);
        digest=(digest*33u)^bins[i];
    }
    return (digest^(hits<<16)^bins[0]^bins[7]) & 0x7fffffffu;
}
