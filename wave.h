// WAV import for existing PCM recordings. No packed casts or allocation from
// untrusted chunk lengths. Decode to the common stereo DMA format at 48 kHz.
enum { WAVE_MAX_FILE=131071, WAVE_MAX_FRAMES=393216 };
typedef struct {
  const B *data;
  U rate,channels,frames,output;
} Wave;

static U wave16(const B *p) {
  return p[0]|((U)p[1]<<8);
}
static U wave32(const B *p) {
  return wave16(p)|(wave16(p+2)<<16);
}
static int waveOpen(Wave *w,const B *src,U bytes) {
  if (bytes<44 || bytes>WAVE_MAX_FILE || wave32(src)!=0x46464952 ||
      wave32(src+4)!=bytes-8 || wave32(src+8)!=0x45564157) return 0;
  Wave r={0};
  U n=0;
  for (U offset=12;offset<bytes;) {
    if (bytes-offset<8) return 0;
    for (U j=0;j<4;j++) if (src[offset+j]<32 || src[offset+j]>126) return 0;
    U tag=wave32(src+offset),length=wave32(src+offset+4);
    offset+=8;
    if (length>bytes-offset || length+(length&1)>bytes-offset) return 0;
    const B *p=src+offset;
    if (tag==0x20746d66) {
      if (r.rate || (length!=16 && (length!=18 || wave16(p+16))) || wave16(p)!=1)
        return 0;
      r.channels=wave16(p+2);
      r.rate=wave32(p+4);
      if ((r.channels!=1 && r.channels!=2) || r.rate<8000 || r.rate>48000 ||
          wave16(p+14)!=16 || wave16(p+12)!=2*r.channels ||
          wave32(p+8)!=2*r.channels*r.rate) return 0;
    } else if (tag==0x61746164) {
      if (r.data || !length) return 0;
      r.data=p;
      n=length;
    }
    offset+=length+(length&1);
  }
  if (!r.data || !r.rate || n%(2*r.channels)) return 0;
  r.frames=n/(2*r.channels);
  r.output=(L)r.frames*48000/r.rate;
  if (!r.output || r.output>WAVE_MAX_FRAMES) return 0;
  *w=r;
  return 1;
}
static U waveDecode(const Wave *w,short (*out)[2],U capacity,U volume) {
  if (w->output>capacity || volume>100) return 0;
  U fraction=0,frame=0;
  for (U i=0;i<w->output;i++) {
    U next=frame+(frame+1<w->frames);
    for (U ch=0;ch<w->channels;ch++) {
      int a=(short)wave16(w->data+(frame*w->channels+ch)*2);
      int b=(short)wave16(w->data+(next*w->channels+ch)*2);
      int sample=(a*(48000-(int)fraction)+b*(int)fraction)/48000;
      out[i][ch]=(short)(sample*(int)volume/100);
    }
    if (w->channels==1) out[i][1]=out[i][0];
    fraction+=w->rate;
    if (fraction>=48000) { fraction-=48000;frame++; }
  }
  return w->output;
}
