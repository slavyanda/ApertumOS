// i8042 in polling mode. Demultiplex ACKs from translated keyboard scancodes.
static int mouseBytes = 3, mouseReady;
static int ready(void) {
  for (int i=0; i<100000; ++i) if (!(in(100)&2)) return 1;
  return 0;
}
static int ctl(B c) { if(!ready()) return 0; out(100,c); return 1; }
static int send(B c) { if(!ready()) return 0; out(96,c); return 1; }
static int readps(int aux) {
  for (int i=0; i<60000; ++i) {
    B status=in(100);
    if(!(status&1)) continue;
    B c=in(96);
    if(!(status&0xc0) && !!(status&32)==aux) return c;
  }
  return -1;
}
static int deviceCmd(int aux, B c) {
  for(int tries=0; tries<3; tries++) {
    if((aux&&!ctl(0xd4)) || !send(c))return 0;
    int a=readps(aux);
    if(a==0xfa)return 1;
    if(a!=0xfe)break;
  }
  return 0;
}
static int rate(B n) { return deviceCmd(1,0xf3) && deviceCmd(1,n); }
static void ps2(void) {
  ctl(0xad); ctl(0xa7);
  for(int i=0;i<128 && (in(100)&1);i++) in(96);
  ctl(0x20);
  int cfg=readps(0);
  ctl(0x60); send((cfg&12)|64);
  ctl(0xae); ctl(0xa8);
  deviceCmd(0,0xf4);
  // First turn off reporting. An ordinary PS/2 mouse will still return ID 0.
  deviceCmd(1,0xf5);
  deviceCmd(1,0xf6);
  if(rate(200)&&rate(100)&&rate(80)&&deviceCmd(1,0xf2)) {
    int id=readps(1);
    if(id==3 || id==4) mouseBytes=4;
  }
  rate(100);
  mouseReady=deviceCmd(1,0xf4);
}
