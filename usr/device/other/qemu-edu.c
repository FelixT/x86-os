#include "../../prog.h"
#include "../../lib/stdio.h"
#include "../../lib/stdlib.h"
#include "../../../lib/string.h"

// qemu edu test device
// port of https://github.com/FelixT/linux-driver

static volatile uint8_t *io; // pci mapped io buffer
static handle_t device_h;

void msg_func(handle_t conn_h, uint32_t flags) {
   (void)conn_h;
   (void)flags;
   uint32_t status = *((volatile uint32_t*)(io+0x24));
   *((volatile uint32_t*)(io+0x64)) = status; // ack - write to 0x64 (interrupt acknowledge register)
   printf("interrupt value 0x%h\n", status);
   if(status == 0x100) {
      printf("dma transfer finished\n"); // TODO: read back value
      exit(0);
	}
   hcontrol(device_h, PCI_CTRL_IRQ_ACK, 0, NULL);
   end_subroutine();
}

void _start() {
   escalate();
   
   device_h = pci_connect(0x1234, 0x11E8);
   if(device_h < 0) {
      printf("PCI connect failed\n");
      exit(1);
   }

   // get BAR0
   io = map(device_h, 0);
   if(!io) {
      printf("PCI map failed\n");
      exit(1);
   }

   uint32_t out = *((uint32_t*)io);
   printf("device id: 0x%h\n", out);

   // calculate factorial
   *((volatile uint32_t*)(io+0x08)) = 6;
   while(*((volatile uint32_t*)(io+0x20)) & 0x01) {} // wait for computation
   out = *((volatile uint32_t*)(io+0x08));
   printf("factorial of 6 is %u\n", out);

   // setup interrupts
   handle_t port_h;
   int r = create_port(NULL, false, &port_h);
   if(r < 0) {
      printf("create_port failed status %i\n", r);
      exit(1);
   }

   if(!hcontrol(device_h, PCI_CTRL_DMA, 1, NULL)) {
      printf("enabling dma failed\n");
      exit(1);
   }

   if(!hcontrol(device_h, PCI_CTRL_IRQ_PORT, port_h, NULL)) {
      printf("setting device irq failed\n");
      exit(1);
   }
   override_msg(&msg_func);

   // raise an example interrupt
   *((volatile uint32_t*)(io+0x60)) = 12;

   // DMA - write to device buffer at 0x40000 size 4096
   uint32_t paddr;
   handle_t dma_h = dma(4096, &paddr);
   if(dma_h < 0) {
      printf("dma failed\n");
      exit(1);
   }
   uint8_t *buf = map(dma_h, 0);
   if(!buf) {
      printf("couldn't map dma\n");
      exit(1);
   }
   strcpy((char*)buf, "test123");
   // copy buf to device's buffer
   *((volatile uint32_t*)(io+0x80)) = paddr; // set source address
   *((volatile uint32_t*)(io+0x88)) = 0x40000; // dest dest (to device's buffer)
   *((volatile uint32_t*)(io+0x90)) = 64; // transfer size
   *((volatile uint32_t*)(io+0x98)) = 0x01 | 0x04; // set DMA command register: start transfer / ram to edu / raise interrupt on finish

   while(true) {
      snooze();
   }

   exit(0);
}
