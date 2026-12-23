// Allocate independent views only when requested. Native runs after
// ExitBootServices. Only the PC Preview is hosted by firmware.
static void *windowAlloc(L bytes) {
#ifdef APERTUM_VM
  if (bytes > (L)PAGE_LIMIT * PAGE_BYTES) return 0;
  return newPages((U)((bytes + PAGE_BYTES - 1) / PAGE_BYTES), 1, PAGE_LIMIT);
#else
  void *p = 0;
  if (!services[8] || !services[9] ||
      ((L (*)(U,L,void **))services[8])(2, bytes, &p) || !p) return 0;
  return memset(p, 0, bytes);
#endif
}
static void windowFree(void *p) {
#ifdef APERTUM_VM
  dropPages(p);
#else
  services[9](p);
#endif
}
