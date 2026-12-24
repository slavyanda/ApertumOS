// One 32-byte PBKDF2-HMAC-SHA256 block for the session verifier.
static void eraseSecret(void *p,int n){volatile B *q=p;while(n--)*q++=0;}
static void deriveSalted(const char *s,int n,B *result,const U *nonce){
 br_hmac_key_context key;
 br_hmac_context h;
 B block[32],counter[]={0,0,0,1};
 br_hmac_key_init(&key,&br_sha256_vtable,s,n);
 for(int i=0;i<100000;i++){
   br_hmac_init(&h,&key,32);
   if(!i){br_hmac_update(&h,nonce,sizeof salt);br_hmac_update(&h,counter,4);}
   else br_hmac_update(&h,block,32);
   br_hmac_out(&h,block);
   for(int j=0;j<32;j++)result[j]=block[j]^(i?result[j]:0);
 }
 eraseSecret(block,sizeof block);eraseSecret(&key,sizeof key);eraseSecret(&h,sizeof h);
}
static int sameSecret(B *a,B *b){return __timingsafe_bcmp(a,b,32)==0;}
static void derive(const char *s,int n,B *result){deriveSalted(s,n,result,salt);}
