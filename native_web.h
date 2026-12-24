NATIVE_EMBED(web);
_Static_assert(WEB_TEXT_CAP<=USER_RAM*PAGE_BYTES, "web output area");

// Input bytes live in a separate read-only NX mapping. A new task has zero
// user memory, no descriptors, no network access and no other user mappings.
static int nativeWeb(char *out,const B *src,U n,int html) {
  NativeTask task={0};
  if (!n || !src || n>WEB_LIMIT || !nativeStart(&task,NATIVE_IMAGE(web))) return 0;
  U pages=(n+PAGE_BYTES-1)/PAGE_BYTES;
  B *input=newPages(pages,1,PAGE_LIMIT);
  int ok=0;
  if (input) {
    memcpy(input,src,n);
    UserSpace *s=task.space;
    userMap(s,96,input,pages,nxBit);
    task.regs.dx=userVA(96);
    U *q=(U *)s->data;
    q[0]=n;
    q[1]=!!html;
    int trap=nativeResume(&task,10);
    if (!trap && q[3]==0x31424557 && q[2]<WEB_TEXT_CAP &&
        userReadRam(s,out,q[2]+1) && !out[q[2]] && nativeText((const B *)out,q[2],1)) ok=1;
    else out[0]=0;
    memset(input,0,pages*PAGE_BYTES);
    dropPages(input);
  }
  nativeDrop(&task);
  return ok;
}
