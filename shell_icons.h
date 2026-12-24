// Original desktop symbols. Render once on a 4x coverage grid then use
// a 34px sprite, including fractional edge coverage on any background.
enum { ICON_COMPUTER=APP_END, ICON_TRASH, ICON_START, ICON_INSTALL, ICON_COUNT };
enum { ICON_SIZE=34, ICON_GRID=ICON_SIZE*4 };
static U symbolGrid[ICON_GRID][ICON_GRID];
static U symbolCache[ICON_COUNT][ICON_SIZE][ICON_SIZE];
static B symbolReady[ICON_COUNT];

static void symbolPanel(int x,int y,int w,int h,int r,U top,U bottom) {
  x*=4; y*=4; w*=4; h*=4; r*=4;
  for (int j=0;j<h;j++) {
    U c=mix(top,bottom,j*256/(h-1));
    int dy=max(0,2*r-1-2*min(j,h-1-j));
    for (int i=0;i<w;i++) {
      int dx=max(0,2*r-1-2*min(i,w-1-i));
      if (dx*dx+dy*dy<=4*r*r) symbolGrid[y+j][x+i]=c;
    }
  }
}

static void symbolStroke(int x,int y,int u,int v,int width,U c) {
  int a=(u-x)*4,b=(v-y)*4,r=width*2;
  int n=max(max(a,-a),max(b,-b));
  for (int k=0;k<=n;k++) {
    int cx=x*4+2+(n ? k*a/n : 0), cy=y*4+2+(n ? k*b/n : 0);
    for (int j=-r;j<r;j++)
      for (int i=-r;i<r;i++)
        if ((2*i+1)*(2*i+1)+(2*j+1)*(2*j+1)<=4*r*r)
          symbolGrid[cy+j][cx+i]=c;
  }
}

static void symbolBuild(int a) {
  const U snow=0xffffff, blue=0x187cec, night=0x123673;
  memset(symbolGrid,0,sizeof symbolGrid);
  switch (a) {
  case ICON_INSTALL:
    symbolPanel(2,18,30,13,4,0x768ba8,0x273953);
    symbolPanel(2,15,30,11,4,0xf6fbff,0xa4c5db);
    symbolPanel(23,27,5,2,1,0x4effba,0x59de87);
    symbolStroke(16,5,16,19,6,0x156ae0);
    symbolStroke(9,13,16,20,5,0x1052b1);
    symbolStroke(16,20,23,13,5,0x1052b1);
    symbolStroke(16,4,16,15,3,0x5bddff);
    break;
  case ICON_START:
    symbolPanel(2,2,30,30,9,0x33c6ff,0x1645df);
    symbolStroke(8,24,16,9,4,snow);
    symbolStroke(17,9,25,24,4,0xc0f7ff);
    symbolStroke(14,21,23,21,3,snow);
    break;
  case HOME:
    symbolPanel(6,13,22,18,3,0x0762ca,0x19b1ff);
    symbolPanel(21,5,5,9,1,0x1385eb,0x0b54c6);
    for(int i=0;i<11;i++)symbolPanel(16-i,5+i,2+i*2,1,0,blue,blue);
    symbolStroke(3,16,16,4,4,0x153eb6);
    symbolStroke(17,4,30,16,4,0x1465f5);
    symbolPanel(13,20,8,11,2,snow,0xabedff);
    symbolPanel(13,27,8,4,0,0xbcefff,0xabedff);
    break;
  case FILES:
    symbolPanel(1,5,14,12,3,0xffbb27,0xd28013);
    symbolPanel(1,8,32,21,3,0xe3870e,0xc55a00);
    symbolPanel(4,10,26,15,2,0xfffdf4,0xffd065);
    symbolPanel(1,13,32,17,3,0xffe76c,0xffad0a);
    symbolPanel(5,24,10,2,1,0xea8b05,0xd27c00);
    break;
  case NOTE:
    symbolPanel(4,3,25,28,4,0x6155ce,0x3841b6);
    symbolPanel(5,4,23,25,3,0xd7e9ff,snow);
    symbolPanel(5,6,3,21,1,0xaab8ff,0xaab8ff);
    for(int i=0;i<4;i++){
      symbolPanel(3,8+i*5,5,2,1,0x6a76bc,0x3c53ac);
      if (i<3)symbolPanel(11,9+i*5,13-2*i,2,1,0x73a6ff,0x638fee);
    }
    symbolStroke(16,28,29,15,5,0xc97908);
    symbolStroke(16,27,28,15,3,0xffd24b);
    symbolStroke(28,15,30,13,5,0xff6162);
    symbolStroke(14,30,15,29,2,night);
    break;
  case TERM:
    symbolPanel(1,4,32,26,5,0x36557b,0x091731);
    symbolPanel(2,5,30,23,4,0x223952,0x091120);
    symbolStroke(6,12,12,17,3,0x80dafb);
    symbolStroke(12,17,6,22,3,0x80dafb);
    symbolPanel(15,21,11,3,1,snow,snow);
    break;
  case SET: {
    static const int teeth[][2]={{0,-13},{9,-9},{13,0},{9,9},{0,13},{-9,9},{-13,0},{-9,-9}};
    for(int i=0;i<8;i++){
      int x=teeth[i][0],y=teeth[i][1];
      symbolStroke(17+x,17+y,17+x/2,17+y/2,6,y<0?0x8594ae:0x455973);
    }
    symbolPanel(4,4,27,27,13,0xabbad0,0x3c4d6e);
    symbolPanel(9,9,17,17,8,0x384c70,0xbaccdf);
    symbolPanel(11,11,13,13,6,0x2cc9ff,0x1758de);
    break;
  }
  case TIMER:
    symbolPanel(13,1,8,6,2,0x345f8b,night);
    symbolStroke(25,10,28,7,4,night);
    symbolPanel(3,4,28,28,14,0xff6047,0xcd2453);
    symbolPanel(6,7,22,22,11,snow,0xfde5e7);
    symbolStroke(16,17,16,10,2,night);
    symbolStroke(16,17,23,20,2,night);
    break;
  case CALC:
    symbolPanel(5,1,24,32,5,0x3f628e,0x17224f);
    symbolPanel(8,4,18,8,2,0x95ead2,0xe3fff0);
    for(int j=0;j<3;j++)
      for(int i=0;i<3;i++)
        symbolPanel(8+i*7,14+j*6,4,4,1,i==2?0xffc458:snow,i==2?0xff8246:0x9fbad6);
    break;
  case PAINT:
    symbolPanel(1,6,28,26,13,0xffde86,0xe47436);
    symbolPanel(5,13,6,6,3,0xff2449,0xda233d);
    symbolPanel(11,9,6,6,3,0x25d88f,0x10ba73);
    symbolPanel(6,21,6,6,3,0x518aff,0x1e47fa);
    symbolPanel(15,20,8,8,4,0x723ab4,0x51259e);
    symbolStroke(18,23,29,5,5,0x273682);
    symbolStroke(21,18,29,5,2,0x6b62ed);
    symbolStroke(18,23,21,18,4,0xe4f6ff);
    break;
  case VIEW:
    symbolPanel(1,4,32,26,5,0x397aee,0x3d43c7);
    symbolPanel(3,6,28,22,3,0x4bbcff,0xe0fbff);
    symbolPanel(21,9,7,7,3,0xfff58a,0xffbf22);
    for(int i=0;i<12;i++)
      symbolPanel(12-3*i/4,15+i,2+3*i/2,1,0,0x16728f,0x16728f);
    for(int i=0;i<8;i++)
      symbolPanel(22-i*2,19+i,2+3*i,1,0,0x13ba9d,0x13ba9d);
    break;
  case GAMES:
    symbolStroke(7,15,5,24,9,0x5027be);
    symbolStroke(26,15,28,24,9,0x5027be);
    symbolPanel(2,7,30,17,8,0xab7cff,0x532bc3);
    symbolStroke(6,15,13,15,3,snow);
    symbolStroke(10,12,10,19,3,snow);
    symbolPanel(20,15,4,4,2,0x91faff,0x4ddaf9);
    symbolPanel(25,11,4,4,2,0xffce56,0xff7640);
    break;
#ifdef APERTUM_VM
  case BROWSER:
    symbolPanel(2,2,30,30,15,0x0bcac9,0x0760e0);
    symbolPanel(5,5,24,24,12,0xdfffff,0x79f9fe);
    symbolPanel(7,5,20,24,10,0x0ec1d2,0x115dd2);
    symbolPanel(11,5,12,24,6,0xbeffff,0x88faff);
    symbolPanel(13,5,8,24,4,0x0eace2,0x0c5ae5);
    symbolPanel(5,16,24,2,0,snow,snow);
    break;
#endif
  case ICON_TRASH:
    symbolPanel(6,7,22,25,5,0x769fc7,0x4583c1);
    symbolPanel(7,7,20,23,4,snow,0xc6def5);
    for(int i=0;i<3;i++)symbolPanel(11+i*5,13,2,13,1,0xa4c6ee,0x7da8d3);
    symbolPanel(12,2,10,5,2,0x7b9cc0,0x5281b1);
    symbolPanel(4,5,26,5,2,0xe1f5ff,0x97bddf);
    break;
  case ICON_COMPUTER:
    symbolPanel(14,23,6,7,0,0x496082,0x15324c);
    symbolPanel(8,29,18,2,1,0x617998,0x192f4a);
    symbolPanel(1,4,32,22,3,0x425982,0x162747);
    symbolPanel(3,6,28,17,1,0x65e5ff,0x1668f0);
    symbolStroke(14,21,25,10,2,0xa7fbff);
    symbolStroke(19,21,25,15,2,0x6bcbff);
    break;
  default:
    symbolPanel(3,4,28,26,7,accent[a],0x246eae);
    symbolPanel(9,10,16,14,3,snow,0xc0eaff);
    symbolStroke(13,14,16,17,2,night);
    symbolStroke(16,17,13,20,2,night);
  }

  for (int j=0;j<ICON_SIZE;j++)
    for (int i=0;i<ICON_SIZE;i++){
      U r=0,g=0,b=0,n=0;
      for(int k=0;k<16;k++){
        U c=symbolGrid[j*4+k/4][i*4+k%4];
        if (!c)continue;
        r+=c>>16;g+=(c>>8)&255;b+=c&255;n++;
      }
      symbolCache[a][j][i]=n ? (n<<24)|((r/n)<<16)|((g/n)<<8)|(b/n) : 0;
    }
  symbolReady[a]=1;
}

void icon(int a,int x,int y) {
  if ((U)a>=ICON_COUNT) return;
  if (!symbolReady[a])symbolBuild(a);
  for(int j=max(-y,0);j<min(ICON_SIZE,H-y);j++)
    for(int i=max(-x,0);i<min(ICON_SIZE,W-x);i++){
      U s=symbolCache[a][j][i];
      if (!s) continue;
      U *p=&buf[y+j][x+i];
      *p=s>>24==16 ? s&0xffffff : mix(*p,s&0xffffff,(s>>24)*16);
    }
}

// On 1024-pixel displays a full taskbar can have 19 independent buttons.
// Sample a smaller symbol inside the button so adjacent hitboxes never overlap.
static inline void compactIcon(int a,int x,int y) {
  if ((U)a>=ICON_COUNT) return;
  if (!symbolReady[a]) symbolBuild(a);
  for (int j=max(-y,0);j<min(26,H-y);++j)
    for (int i=max(-x,0);i<min(26,W-x);++i) {
      U c=symbolCache[a][(j*2+1)*ICON_SIZE/52][(i*2+1)*ICON_SIZE/52];
      if (c) buf[y+j][x+i]=mix(buf[y+j][x+i],c&0xffffff,(c>>24)*16);
    }
}
