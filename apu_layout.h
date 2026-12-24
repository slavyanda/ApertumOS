#ifndef APERTUM_APU_LAYOUT
#define APERTUM_APU_LAYOUT
// Fixed clusters on the 64 MiB AFS4 EFI system partition. The two state
// sectors are 32 KiB apart. Neither cluster belongs to BOOTX64.EFI.
enum {
  APU_FAT=1024, APU_DATA=32+2*APU_FAT, APU_CLUSTERS=8192,
  APU_LIMIT=512*APU_CLUSTERS, APU_JOURNAL=3*APU_CLUSTERS,
  APU_RESERVE=2*APU_CLUSTERS+2,APU_MAGIC=0x31524241,
  APU_SLOT1=APU_DATA+APU_CLUSTERS-2,
  APU_SLOT2=APU_SLOT1+APU_CLUSTERS, APU_STATE=APU_SLOT2+APU_CLUSTERS
};
typedef struct { U bytes,revision; B digest[32]; } ApuBank;
typedef struct {
  U magic,generation,serial,active,previous,pending,trial,peak;
  B key[32];
  ApuBank banks[2];
  B reserved[364];
  U crc;
} ApuJournal;
_Static_assert(sizeof(ApuJournal)==512 && __builtin_offsetof(ApuJournal,crc)==508,
               "APU journal layout");
_Static_assert(APU_STATE+64<ESP_SIZE,"all reserved slots must fit in the ESP");
static const char apuNames[4][12]={"APBANKA BIN","APBANKB BIN","APSTATEADAT","APSTATEBDAT"};
static U apuCluster(U file) {
  return file<2?(file+1)*APU_CLUSTERS:APU_JOURNAL+(file-2)*64;
}
#endif
