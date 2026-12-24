// UI labels can be measured and centered without changing cursor positioning
// in the terminal, editor, firmware picker or A1 applications.
static const B *labelGlyph(const char **s) {
  int a=(B)*(*s)++;
  if ((a==208 || a==209) && **s)
    a=((a&31)*64+(*(*s)++&63))-784;
  if (a==241) a=320;
  return uiGlyph[a<0 || a>=322 ? '?' : a];
}
static int uiWidth(const char *s) {
  int w=0;
  while (*s) w+=*labelGlyph(&s);
  return w;
}
static int uiText(int x,int y,U fg,const char *s) {
  while (*s) {
    const B *mask=labelGlyph(&s);
    int advance=*mask++;
    for (int j=0;j<18;j++)
      for (int i=0;i<18;i++) {
        int a=*mask++;
        if (a && (U)(y+j)<H && (U)(x+i)<W) {
          U *p=&buf[y+j][x+i];
          *p=mix(*p,fg,a);
        }
      }
    x+=advance;
  }
  return x;
}

// A clipped label is valid until the next call. Measure whole glyphs so
// the ellipsis never splits a Cyrillic character or exceeds the button.
static char *uiLabel(char *name,int width) {
  static char out[256];
  if(uiWidth(name)<=width) return name;
  width-=uiWidth("...");
  if(width<0) return "";
  const char *s=name;
  int end=0;
  while(*s) {
    width-=*labelGlyph(&s);
    if(width<0 || s-name>252) break;
    end=s-name;
  }
  for(int i=0;i<end;i++) out[i]=name[i];
  for(int i=0;i<3;i++) out[end++]='.';
  out[end]=0;
  return out;
}
