// QEMU Intel 82801AA, PCM out, 48 kHz stereo signed 16-bit. No IRQ.
static U mixer, busMaster;
static int volumePct=60;
static short samples[14400][2] __attribute__((aligned(16)));
static U bdl[32][2] __attribute__((aligned(16)));
static void sound16(U port,U v){
  asm volatile("outw %%ax,%%dx"::"a"(v),"d"(port):"memory");
}
static void sound32(U port,U v){
  asm volatile("outl %%eax,%%dx"::"a"(v),"d"(port):"memory");
}
static void audioInit(void){
  if((L)(samples+14400)>0xffffffffULL || (L)(bdl+32)>0xffffffffULL)return;
  for(U i=0;i<32;i++){
    U dev=0x80000000u|(i<<11);
    if(pciRead(dev)!=0x24158086)continue;
    U a=pciRead(dev+16),b=pciRead(dev+20);
    if(!(a&1)||!(b&1)||a<5||b<5||a>0xff01||b>0xffc1)return;
    sound16(0xcfc,pciRead(dev+4)|5);
    mixer=a&~3u;busMaster=b&~3u;
    sound32(busMaster+44,2);
    sound16(mixer,0);
    sound16(mixer+2,0);
    sound16(mixer+24,0x0808);
    bdl[0][0]=(U)(L)samples;
    bdl[0][1]=28800;
    return;
  }
}
static void playTone(int change){
  if(!busMaster)return;
  volumePct=clamp(volumePct+change,0,100);
  out(busMaster+27,0);
  out(busMaster+27,2);
  int tries=10000;
  while(in(busMaster+27)&2)if(!--tries)return;
  for(int i=0;i<14400;i++){
    int phase=i%(i<7200?100:75);
    int wave=phase*400/(i<7200?100:75);
    int fade=min(240,min(i%7200,7199-i%7200));
    samples[i][0]=samples[i][1]=(min(wave,400-wave)-100)*volumePct*fade/240;
  }
  sound32(busMaster+16,(U)(L)bdl);
  out(busMaster+21,0);
  out(busMaster+27,1);
}
