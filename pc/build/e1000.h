// PC preview: firmware owns all PCI devices.
static U *nic, received, sent;
static B mac[6],packet[1514];
static void transmit(int n){(void)n;}
static void pollEthernet(void){}
#define REG(x) 0U
