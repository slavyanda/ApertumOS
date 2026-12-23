#include "upstream/freebsd/strlcpy.c"
#include "upstream/freebsd/strlcat.c"
#include "bsd_lib.h"
int main(void) {
 char b[5];
 if(strlcpy(b,"abcdef",sizeof b)!=6 || b[4]!=0) return 1;
 if(strlcat(b,"xy",sizeof b)!=6 || b[4]!=0) return 2;
 if(strlcpy(b,"ab",sizeof b)!=2) return 3;
 if(strlcat(b,"c",sizeof b)!=3 || b[2]!='c') return 4;
 if(strlcpy(b,"x",0)!=1 || b[2]!='c') return 5;
 if(__timingsafe_bcmp("abc","abc",3) || !__timingsafe_bcmp("abc","abd",3)) return 6;
 return 0;
}
