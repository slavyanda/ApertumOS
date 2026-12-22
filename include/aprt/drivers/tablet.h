#pragma once
#ifndef CONFIG_APRT_DRV_TABLET
#define CONFIG_APRT_DRV_TABLET 0
#endif
typedef struct { int x,y,buttons,wheel; } AprPoint;
static int aprDecode(const unsigned char *r,unsigned n,int w,int h,AprPoint *p){
 if(!r||!p||n!=6||w<=0||h<=0||w>32768||h>32768||(r[2]&128)||(r[4]&128))return 0;
 int x=r[1]+256*r[2],y=r[3]+256*r[4];
 *p=(AprPoint){(x*(w-1)+16383)/32767,(y*(h-1)+16383)/32767,r[0]&3,(signed char)r[5]};
 return 1;
}
