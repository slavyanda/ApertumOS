static Fn *console,*keys,*services;
static void say16(unsigned short *s){console[1](console,s);}
#define SAY(s) say16(L##s)
static int pollBootKey(void){
  unsigned short k[2]={0,0};
  if(keys[1](keys,k))return -1;
  return k[1]?k[1]:0x10000+k[0];
}
static int key16(void){
 unsigned short k[2];
 while(keys[1](keys,k))services[31]((void*)10000);
 return k[1];
}
