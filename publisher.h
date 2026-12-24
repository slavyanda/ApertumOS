#ifndef APERTUM_PUBLISHER
#define APERTUM_PUBLISHER
#include <bearssl.h>
static U apsGet(const B *p) {
  return p[0]|((U)p[1]<<8)|((U)p[2]<<16)|((U)p[3]<<24);
}
static void publisherDigest(const B *modulus,B digest[32]) {
  // DER SubjectPublicKeyInfo of an RSA-2048 key with fixed exponent 65537.
  static const B prefix[]={
    0x30,0x82,1,0x22,0x30,0x0d,6,9,0x2a,0x86,0x48,0x86,0xf7,0x0d,1,1,1,5,0,
    3,0x82,1,0x0f,0,0x30,0x82,1,0x0a,2,0x82,1,1,0
  },suffix[]={2,3,1,0,1};
  br_sha256_context h;
  br_sha256_init(&h);
  br_sha256_update(&h,prefix,sizeof prefix);
  br_sha256_update(&h,modulus,256);
  br_sha256_update(&h,suffix,sizeof suffix);
  br_sha256_out(&h,digest);
}
// The two packet types authenticate their complete, typed metadata, their
// payload and the verifying public key. Verify only after length validation.
static int publisherVerify(B *data,U length,const B *pin) {
  if (length<512) return 0;
  B *modulus=data+length-512;
  if (!(modulus[0]&128) || !(modulus[255]&1)) return 0;
  B digest[32],value[32]={0},exponent[]={1,0,1};
  publisherDigest(modulus,digest);
  if (pin && __timingsafe_bcmp(pin,digest,32)) return 0;
  br_rsa_public_key key={modulus,256,exponent,sizeof exponent};
  br_sha256_context h;
  br_sha256_init(&h);
  br_sha256_update(&h,data,length-256);
  br_sha256_out(&h,digest);
  return br_rsa_i31_pkcs1_vrfy(data+length-256,256,BR_HASH_OID_SHA256,32,&key,value)
         && !__timingsafe_bcmp(digest,value,32);
}
#endif
