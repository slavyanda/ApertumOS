#ifndef APERTUM_LAYOUT4
#define APERTUM_LAYOUT4
// Native disk layout, all LBAs are absolute 512-byte sectors. The final
// 33 sectors belong to the backup GPT. AFS3 keeps its original geometry.
enum { SSD_MIN = 262144, ESP_START = 2048, ESP_SIZE = 131072,
       A4_BASE = ESP_START + ESP_SIZE, A4_META = 4096, A4_STRIDE = 512,
       A4_INBOX = 5120, A4_POOL = 10240, A4_MAGIC = 0x34534641, A4_PAGE = 8 };
typedef struct { L first, bytes; } A4Range;
_Static_assert(sizeof(A4Range)==16, "on-disk range");
static const B dataKind[] = {0xdb,0x21,0xa8,0x55,0x6b,0,0x16,0x4e,
                             0xa4,0xcc,0x14,0x09,0x43,0xe4,0x12,0x34};
static const B espKind[] = {0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,
                            0xba,0x4b,0,0xa0,0xc9,0x3e,0xc9,0x3b};
typedef struct {
  B mark[16];
  L base, end;
  U version, sectorBytes, meta, stride, pool, count;
  B disk[16], reserved[436];
  U crc;
} A4Super;
_Static_assert(sizeof(A4Super)==512, "AFS4 superblock");
static int validSuper(const A4Super *s, L sectors, const B *guid) {
  return sectors >= SSD_MIN && sectors <= (1ULL<<48) &&
         !memcmp(s->mark,"APERTUM-VOLUME44",16) && s->base==A4_BASE &&
         s->end==sectors-33 && s->version==4 && s->sectorBytes==512 &&
         s->meta==A4_META && s->stride==A4_STRIDE && s->pool==A4_POOL &&
         s->count==768 && !memcmp(s->disk,guid,16) && s->crc==checksum(s,508);
}
#endif
