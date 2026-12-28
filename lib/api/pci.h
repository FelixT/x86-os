#ifndef API_PCI_H
#define API_PCI_H

typedef enum {
   PCI_CTRL_DMA, // arg: enable (1/0)
   PCI_CTRL_IRQ_PORT, // arg: port handle
   PCI_CTRL_IRQ_ACK
} pci_ctrl_t;

#endif