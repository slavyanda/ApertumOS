// x86-64 four-level identity map. Use private 4 KiB tables, including for
// high PCI BARs. Unmapped holes, null and the lower stack guard stay absent.
enum { PTE_WRITE = 2, PTE_UC = 24, STACK_PAGES = 64 };
static L *kernelRoot;
static L nxBit, stackBase;
static U tablePages;

static L *newTable(void) {
  L *page = newPages(1, 1, PAGE_LIMIT);
  if (page) ++tablePages;
  return page;
}

static L *pageEntry(L address, int create) {
  L *p = kernelRoot;
  for (int shift = 39; shift >= 21; shift -= 9) {
    L *entry = p + ((address >> shift) & 511);
    if (!(*entry & 1)) {
      if (!create) return 0;
      L *next = newTable();
      if (!next) return 0;
      *entry = (L)next | PTE_WRITE | 1;
    }
    p = (L *)(*entry & ~4095ULL);
  }
  return p + ((address >> 12) & 511);
}

static int mapPages(L start, L bytes, L flags) {
  if (start < PAGE_BYTES || !bytes || start >= (1ULL << 47) ||
      bytes > (1ULL << 47) - start) return 0;
  for (L addr = start & ~4095ULL; addr < start + bytes; addr += PAGE_BYTES) {
    L *entry = pageEntry(addr, 1);
    if (!entry || (*entry & 1 && ((*entry ^ flags) & PTE_UC))) return 0;
    *entry = addr | flags | PTE_WRITE | 1;
  }
  return 1;
}

static int mapDevice(L base, L bytes) {
  if (!bytes || bytes > (256ULL << 20) ||
      (base < stackBase + PAGE_BYTES && (base >= stackBase || stackBase-base < bytes)))
    return 0;
  return mapPages(base, bytes, nxBit | PTE_UC);
}

#include "kernel_image.h"
extern const B __ImageBase[];
static int kernelSection(void *context,U offset,U bytes,int writable,int executable) {
  L first=(L)context+offset;
  for (L page=first;page-first<bytes;page+=PAGE_BYTES) {
    L *p=pageEntry(page,0);
    if (!p || !(*p&1) || (*p&PTE_UC) || (*p&0x000ffffffffff000ULL)!=page) return 0;
    *p=page|1|(writable?PTE_WRITE:0)|(executable?0:nxBit);
  }
  return 1;
}
static int kernelProtection(void) {
  L cr0;
  asm volatile("movq %%cr0,%0":"=r"(cr0));
  L *code=pageEntry((L)kernelProtection,0);
  L *data=pageEntry((L)&kernelRoot,0);
  L *head=pageEntry((L)__ImageBase,0);
  return (cr0&(1u<<16)) && code && data && head && (*code&(nxBit|7))==1 &&
         (*data&(nxBit|7))==(nxBit|3) && (*head&(nxBit|7))==(nxBit|1);
}

static void allowNX(void) {
  U a, b, c, d;
  asm volatile("cpuid" : "=a"(a),"=b"(b),"=c"(c),"=d"(d) : "a"(0x80000000u));
  if (a < 0x80000001u) return;
  asm volatile("cpuid" : "=a"(a),"=b"(b),"=c"(c),"=d"(d) : "a"(0x80000001u));
  if (!(d & (1u << 20))) return;
  asm volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(0xc0000080u));
  asm volatile("wrmsr" :: "a"(a | 0x800), "d"(d), "c"(0xc0000080u));
  nxBit = 1ULL << 63;
}

// Ring 0 code/data (08,10), ring 3 code/data (1b,23 with RPL), and the
// two-slot 64-bit TSS descriptor (28) installed after the IDT is live.
static L gdt[] = {0, 0x00af9b000000ffffULL, 0x00cf93000000ffffULL,
                  0x00affb000000ffffULL, 0x00cff3000000ffffULL, 0, 0};
static struct __attribute__((packed)) { unsigned short limit; L base; } gdtr =
  {sizeof gdt - 1, (L)gdt};

// EFI x64 calling convention. The old stack is not touched after CR3 changes.
// Drop global translations, switch CS, reserve the Windows x64 shadow space.
__attribute__((naked,noreturn))
static void enterKernel(L root, L stack, void *descriptor, void (*entry)(void)) {
  asm volatile("cli\n cld\n lgdt (%r8)\n movq %cr4,%rax\n andq $-129,%rax\n"
               "movq %rax,%cr4\n movq %rcx,%cr3\n movq %rdx,%rsp\n"
               "movq %cr0,%rax\n orq $65536,%rax\n movq %rax,%cr0\n"
               "pushq $8\n leaq 1f(%rip),%rax\n pushq %rax\n lretq\n"
               "1: movw $16,%ax\n movw %ax,%ds\n movw %ax,%es\n movw %ax,%ss\n"
               "xorq %rbp,%rbp\n subq $32,%rsp\n callq *%r9\n"
               "2: cli\n hlt\n jmp 2b");
}

static int memoryInit(const B *memory, L length, L step) {
  if (!framesInit(memory, length, step)) return 0;
  allowNX();
  kernelRoot = newTable();
  stackBase = (L)newPages(STACK_PAGES + 1, 1, PAGE_LIMIT);
  if (!kernelRoot || !stackBase) return 0;
  for (L i = 0; i < length; i += step) {
    MemoryRange r;
    memcpy(&r, memory + i, sizeof r);
    // LoaderCode and LoaderData include the running PE and GOP surfaces.
    if (r.type == 1 || r.type == 2) {
      if (!mapPages(r.base, r.pages << 12, nxBit)) return 0;
    } else if (r.type == 7 && !(r.flags & (1ULL << 63))) {
      L start = r.base, end = start + (r.pages << 12);
      if (start < (1 << 20)) start = 1 << 20;
      if (end > (L)PAGE_LIMIT << 12) end = (L)PAGE_LIMIT << 12;
      if (end > start && !mapPages(start, end-start, nxBit)) return 0;
    }
  }
  if (((L)__ImageBase&4095) || !imagePermissions(__ImageBase,kernelSection,(void *)__ImageBase))
    return 0;
  L *guard = pageEntry(stackBase, 0);
  if (!guard) return 0;
  *guard = 0;
#ifdef APERTUM_VIRTIO_GPU
  if (vgStaged) return 1; // Already covered by the LoaderData identity map.
#endif
  return mapDevice((L)video, (L)pitch * H * sizeof(U));
}

// Exercise the active address space and DMA allocator from the shell.
static int memoryCheck(void) {
  L cr3, rsp;
  asm volatile("movq %%cr3,%0\n movq %%rsp,%1" : "=r"(cr3), "=r"(rsp));
  L *zero = pageEntry(0, 0), *guard = pageEntry(stackBase, 0);
  if (!kernelProtection() || cr3 != (L)kernelRoot || (zero && *zero) || !guard || *guard ||
      rsp < stackBase + PAGE_BYTES || rsp >= stackBase + (STACK_PAGES+1)*PAGE_BYTES)
    return 0;
  U before = frameFree;
  volatile B *probe = newPages(4, 4, DMA_TOP);
  if (!probe) return 0;
  int ok = !((L)probe & (4*PAGE_BYTES - 1)) && frameFree == before - 4;
  for (U i = 0; i < 4; ++i) {
    L address = (L)probe + i * PAGE_BYTES;
    L *pte = pageEntry(address, 0);
    if (!pte || (*pte & ~0x60ULL) != (address | nxBit | PTE_WRITE | 1)) ok = 0;
    if (probe[i * PAGE_BYTES]) ok = 0;
    probe[i * PAGE_BYTES] = 1+i;
  }
  for (U i = 0; i < 4; ++i)
    if (probe[i * PAGE_BYTES] != 1+i) ok = 0;
  if (!dropPages((void *)probe)) return 0;
  // Also exercise a real page above the 32-bit DMA aperture when available.
  U high = framesIn(1, 1, DMA_TOP, PAGE_LIMIT);
  if (high) {
    volatile L *word = (volatile L *)((L)high << 12);
    *word = (L)word;
    if (*word != (L)word) ok = 0;
    *word = 0;
    if (!framesRelease(high)) return 0;
  }
  return frameFree == before && ok;
}
