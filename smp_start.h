// A SIPI starts CS at the page's physical base, IP=0, in real mode.
// The bootstrap needs neither a stack nor any link-time absolute addresses.
// At +0x400 the BSP provides a flat temporary GDT and the 64-bit target.
asm(".text\n"
    ".globl apStartup,apLongMode,apCodeEnd\n"
    ".code16\n"
    "apStartup:\n cli\n cld\n movw %cs,%ax\n movw %ax,%ds\n"
    "movzwl %ax,%ebx\n shll $4,%ebx\n"
    "lgdtl 0x408\n"
    "movl $0x620,%eax\n movl %eax,%cr4\n"
    "movl 0x400,%eax\n movl %eax,%cr3\n"
    "movl $0xc0000080,%ecx\n rdmsr\n orl 0x404,%eax\n wrmsr\n"
    "movl $0x80010033,%eax\n movl %eax,%cr0\n"
    // 32-bit far JMP to the absolute destination and selector at DS:040e.
    ".byte 0x66,0xff,0x2e,0x0e,0x04\n"
    ".code64\n"
    "apLongMode:\n movl %ebx,%ebx\n"
    "movw $0x10,%ax\n movw %ax,%ds\n movw %ax,%es\n movw %ax,%ss\n"
    "xorw %ax,%ax\n movw %ax,%fs\n movw %ax,%gs\n"
    "movq 0x418(%rbx),%rsp\n xorq %rbp,%rbp\n"
    "movq 0x420(%rbx),%rcx\n subq $32,%rsp\n callq *0x428(%rbx)\n"
    "1: cli\n hlt\n jmp 1b\n"
    "apCodeEnd:\n");
extern const B apStartup[],apLongMode[],apCodeEnd[];
typedef struct __attribute__((packed)) {
  U cr3, efer;
  unsigned short limit;
  U base, target;
  unsigned short cs;
  U reserved;
  L stack, context, entry;
  L segments[3];
} ApLaunch;
_Static_assert(__builtin_offsetof(ApLaunch,stack)==24 &&
               __builtin_offsetof(ApLaunch,segments)==48,"SIPI record");
