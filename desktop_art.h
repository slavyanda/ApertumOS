// "Wave". Each silk fold consists of two cubic edges and a graduated
// cross-section. Paint once into the cached desktop surface.
typedef struct { int x,y; } WavePoint;
typedef struct { U rim, edge, face, back, core; } WaveShade;

static int waveLerp(int a,int b,int t) { return a+(((b-a)*t)>>12); }
static int waveCubic(int a,int b,int c,int d,int t) {
  a=waveLerp(a,b,t);
  b=waveLerp(b,c,t);
  c=waveLerp(c,d,t);
  return waveLerp(waveLerp(a,b,t),waveLerp(b,c,t),t);
}

typedef struct {
  WavePoint peak, left[3], right[3];
  WaveShade shade;
  int glow, reverse;
} WaveFold;
typedef struct { int phase, previous; } WaveSweep;

static int waveEdge(WavePoint a,const WavePoint *p,int y,WaveSweep *s,int *slope) {
  int t=s->phase;
  while (t<4096 && waveCubic(a.y*64,p[0].y*64,p[1].y*64,p[2].y*64,t)<y) t++;
  int x=waveCubic(a.x*64,p[0].x*64,p[1].x*64,p[2].x*64,t)*W/1280;
  int dx=x-s->previous;
  *slope=s->phase ? clamp(max(dx,-dx),64,768) : 320;
  s->phase=t;
  s->previous=x;
  return x;
}

// Positions and derivatives use 6 fractional bits. The two edges can have
// very different gradients near a crest, so antialias each independently.
static int waveBand(const WaveFold *fold,WaveSweep *s,int y,U *row,int rear) {
  int dx0,dx1;
  int x0=waveEdge(fold->peak,fold->left,y,s,&dx0);
  int x1=waveEdge(fold->peak,fold->right,y,s+1,&dx1);
  if(x1-x0<128 || x0>=64*W || x1<=0) return rear;
  int spread=y/64-fold->glow;
  int light=clamp(256-spread*spread/410,0,256);
  int cap=clamp(250-(y/64-fold->peak.y)*5,0,250);
  const WaveShade *p=&fold->shade;
  U edge=mix(p->edge,p->rim,light*2/5);
  U face=mix(p->back,p->face,light*3/4+64);
  U center=mix(p->core,p->back,light/2);
  U inner=mix(p->core,p->face,cap*2/3);
  int start=max(0,(x0-dx0/2)/64);
  int end=min(W,(x1+dx1/2+63)/64);
  int step=(1<<28)/(x1-x0);
  int v=(start*64+32-x0)*step;
  for(int x=start;x<end;x++,v+=64*step) {
    int u=fold->reverse?256-(v>>20):v>>20;
    U col=u<5 ? mix(p->rim,edge,u*51)
      :u<77 ? mix(edge,face,(u-5)*256/72)
      :u<192 ? mix(face,center,(u-77)*256/115)
      :mix(center,inner,(u-192)*4);
    int left=x*64+32-x0, right=x1-x*64-32;
    if(left<dx0*2 || right<dx1*2) {
      int distance=min(left*64/dx0,right*64/dx1);
      col=mix(col,p->rim,(128-distance)*3/4);
      if(distance<32)col=mix(row[x],col,(32+distance)*4);
    }
    row[x]=col;
  }
  // Fade a shadow over the preceding fold only, never over the sky.
  int reach=min(H/11,rear-end);
  for(int k=0;k<reach;k++) {
    int t=(reach-k)*(256-cap)/reach;
    row[end+k]=mix(row[end+k],0x030848,t*t/470);
  }
  return max(rear,end);
}

static void waveRows(int begin,int end) {
  // Surf crest and lit undersides.
  WaveShade cloud={0xeaffff,0xa0eaff,0x358aff,0x1435c9,0x071585};
  WaveShade sky={0xc6faff,0x50c4ff,0x2563ff,0x1722b3,0x050e6d};
  WaveShade deep={0x8feaff,0x377bff,0x313af7,0x17188a,0x0d0e58};
  WaveShade ice={0xf2ffff,0xacfdff,0x33baff,0x1957f6,0x0a28b3};
  const WaveFold fold[]={
    {{1110,198},{{854,198},{991,582},{130,880}},{{1289,198},{1078,573},{1420,880}},ice,340,0},
    {{1040,165},{{739,165},{1012,582},{280,880}},{{1250,165},{1001,670},{1510,880}},cloud,204,1},
    {{912,72},{{662,72},{652,523},{130,880}},{{1240,72},{789,692},{1500,880}},cloud,160,1},
    {{808,43},{{552,43},{676,489},{-60,880}},{{1190,43},{660,641},{1340,880}},cloud,330,0},
    {{757,80},{{465,80},{684,490},{-120,880}},{{1070,80},{625,584},{1240,880}},ice,421,1},
    {{688,125},{{486,125},{503,521},{-240,880}},{{1055,125},{495,524},{985,880}},sky,198,1},
    {{704,160},{{516,160},{500,524},{-224,880}},{{962,160},{451,539},{940,880}},deep,295,1},
    {{612,193},{{386,193},{548,604},{-536,880}},{{935,193},{284,662},{1000,880}},cloud,388,0},
    {{518,287},{{296,287},{420,530},{-640,880}},{{833,287},{253,670},{792,880}},sky,355,1},
    {{449,338},{{295,338},{429,625},{-520,880}},{{738,338},{184,608},{736,880}},deep,443,1},
    {{342,445},{{140,445},{380,574},{-900,880}},{{839,445},{-150,734},{713,880}},ice,521,0},
  };
  enum { FOLDS=sizeof fold/sizeof fold[0] };
  WaveSweep sweep[FOLDS][2]={0};
  // The antialiasing gradient uses the preceding scanline. Reconstruct
  // its two cubic parameters independently at each partition boundary.
  if (begin) {
    int y=(begin-1)*51200/H;
    for (int j=0;j<FOLDS;j++) if (y>=fold[j].peak.y*64) {
      int slope;
      waveEdge(fold[j].peak,fold[j].left,y,sweep[j],&slope);
      waveEdge(fold[j].peak,fold[j].right,y,sweep[j]+1,&slope);
    }
  }
  for(int row=begin;row<end;row++) {
    int y=row*51200/H;
    int v=y/200;
    int t=120-v;
    U left=mix(0x397fdb,0x0d41ab,v);
    U right=mix(0xbde9ff,0x418cff,v);
    for(int x=0;x<W;x++) {
      int u=x*256/W,d=u-183;
      int bloom=clamp(233-(d*d+t*t)/195,0,230);
      buf[row][x]=mix(mix(left,right,u),0xedffff,bloom);
    }
    int rear=0;
    for(int i=0;i<FOLDS;i++)
      if(y>=fold[i].peak.y*64)rear=waveBand(&fold[i],sweep[i],y,buf[row],rear);
  }
}

static void waveWallpaper(void) {
#ifdef APERTUM_SMP
  smpRows(H,waveRows);
#else
  waveRows(0,H);
#endif
}
