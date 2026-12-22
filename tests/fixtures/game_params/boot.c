// Original disc-boot program, without SDK dependencies or console content.
extern int load_module(unsigned),boot_check(unsigned*,unsigned*,void*,char*);
extern int permit(char*,char*),get_int(int,unsigned*),get_text(int,char*,unsigned);
static char root[128],usr[128],title[128],version[16];
static unsigned type,attr,words[3]={0xcafebabe,0xdeadbeef,0xdecafbad};
static int same(const char *a,const char *b) {
    while (*a && *a==*b) {++a;++b;}
    return *a==*b;
}
static int integer(int id,unsigned value) {
    words[1]=0xdeadbeef;
    return !get_int(id,words+1) && words[1]==value && words[0]==0xcafebabe && words[2]==0xdecafbad;
}
int startup(void) {
    if(load_module(0x3e) || boot_check(&type,&attr,0,0) || type!=1) return 11;
    if(permit(root,usr) || !same(usr,"/dev_bdvd/PS3_GAME/USRDIR")) return 12;
    if(get_text(0,title,sizeof(title))) return 13;
    const int second=same(title,"Open Moon"),missing=same(title,"Open Empty");
    if(!second && !missing && !same(title,"Open Sun")) return 14;
    if(!integer(102,second?0:5) || !integer(103,second?8:5)) return 15;
    if(missing) {
        words[1]=0xdeadbeef;
        if(get_int(104,words+1)==0 || words[1]!=0xdeadbeef) return 16;
    } else if(!integer(104,second?0x105:0x201)) return 17;
    if(get_text(101,version,sizeof(version)) || !same(version,second?"02.36":"01.23")) return 18;
    if(get_text(105,version,sizeof(version)) || !same(version,second?"04.8000":"03.4100")) return 19;
    if(get_text(106,version,sizeof(version)) || !same(version,second?"09.87":"01.02")) return 20;
    words[1]=0xdeadbeef;
    if(!get_int(101,words+1) || words[1]!=0xdeadbeef || !get_int(102,0)) return 21;
    return missing?44:second?43:42;
}
