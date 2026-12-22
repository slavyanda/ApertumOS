#include <assert.h>
#include "aprt/drivers/tablet.h"
int main(void){
 AprPoint p;unsigned char a[]={3,255,127,255,127,255};
 assert(aprDecode(a,6,1280,800,&p)&&p.x==1279&&p.y==799&&p.buttons==3&&p.wheel==-1);
 assert(!aprDecode(a,5,1280,800,&p)&&!aprDecode(a,7,1280,800,&p));
 a[2]=128;assert(!aprDecode(a,6,1280,800,&p));
 a[2]=64;a[1]=0;a[3]=0;a[4]=0;
 assert(aprDecode(a,6,1024,768,&p)&&p.x==512&&p.y==0);
 assert(!aprDecode(a,6,0,1,&p)&&!aprDecode(a,6,1,1,0));
}
