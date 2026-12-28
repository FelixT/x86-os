// https://upload.wikimedia.org/wikipedia/commons/c/ca/Pci-config-space.svg

#include "pci.h"

#include "debug.h"
#include "memory.h"
#include "paging.h"
#include "msg.h"
#include "interrupts.h"

// pci driver using config access mechanism #1

#define CONFIG_ADDRESS 0xCF8
#define CONFIG_DATA 0xCFC

#define PCI_BUS_COUNT 256
#define PCI_SLOT_COUNT 32
#define PCI_FUNC_COUNT 8

#define PCI_MAX_DEVICES 32
pci_device_t pci_devices[PCI_MAX_DEVICES];
int pci_device_count = 0;

uint32_t pci_config_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset) {
   uint32_t addr = (1u << 31) | (bus << 16) | (slot << 11) | (func << 8) | (offset & 0xFC); // aligned
   outl(CONFIG_ADDRESS, addr);
   return inl(CONFIG_DATA);
}

void pci_config_write32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset, uint32_t value) {
   uint32_t addr = (1u << 31) | (bus << 16) | (slot << 11) | (func << 8) | (offset & 0xFC);
   outl(CONFIG_ADDRESS, addr);
   outl(CONFIG_DATA, value);
}

uint32_t pci_config_read32_dev(pci_device_t *device, uint8_t offset) {
   return pci_config_read32(device->bus, device->slot, device->func, offset);
}

void pci_config_write32_dev(pci_device_t *device, uint8_t offset, uint32_t value) {
   return pci_config_write32(device->bus, device->slot, device->func, offset, value);
}

// refresh pci_devices at boot
void pci_check_devices() {
   pci_device_count = 0;
   for(uint16_t bus = 0; bus < PCI_BUS_COUNT; bus++) {
      for(uint8_t slot = 0; slot < PCI_SLOT_COUNT; slot++) {
         for(uint8_t func = 0; func < PCI_FUNC_COUNT; func++) {
            if(pci_device_count == PCI_MAX_DEVICES) return;
            uint32_t id = pci_config_read32(bus, slot, func, 0x00);
            uint16_t vendor = id & 0xFFFF;
            if(vendor == 0xFFFF) break;
            pci_device_t *device = &pci_devices[pci_device_count];
            uint16_t device_id = id >> 16;
            device->bus = bus;
            device->slot = slot;
            device->func = func;
            device->vendor = vendor;
            device->device = device_id;
            device->inst = NULL;
            device->port = NULL;
            uint32_t dw3 = pci_config_read32(bus, slot, func, 0x0C);
            uint8_t header_type = (dw3 >> 16) & 0xFF;
            pci_device_count++;
            if(func == 0 && !(header_type & 0x80)) break; // single-function device
         }
      }
   }
}

pci_device_t *pci_find_device(uint16_t vendor, uint16_t device_id) {
   for(int i = 0; i < pci_device_count; i++) {
      pci_device_t *device = &pci_devices[i];
      if(vendor == device->vendor && device_id == device->device)
         return device;
   }
   return NULL;
}

#define PCI_CMD_IO (1 << 0)
#define PCI_CMD_MMIO (1 << 1)
#define PCI_CMD_DMA (1 << 2) // bus mastering
#define PCI_CMD_INTX_DISABLE (1 << 10)

#define PCI_STATUS_INT (1 << 3)

static void pci_set_intx(pci_device_t *device, bool enable) {
   uint32_t cmd = pci_config_read32_dev(device, 0x04) & 0xFFFF;
   cmd = enable ? (cmd & ~PCI_CMD_INTX_DISABLE) : (cmd | PCI_CMD_INTX_DISABLE);
   pci_config_write32_dev(device, 0x04, cmd);
}

// map device
bool pci_map(kobj_inst_t *inst, int index, kobj_mapping_t *mapping) {
   if(index < 0 || index >= 6) return false;
   pci_device_t *device = inst->data;

   pci_device_bar_t *bar = &device->bars[index];
   if(bar->type != PCI_BAR_MEM) return false;
   mapping->paddr = bar->bar;
   mapping->size = bar->size;
   mapping->no_cache = 1;
   return true;
}

static void pci_remove_handler(pci_device_t *device) {
   if(device->irq) {
      pci_set_intx(device, false); // disable device interrupts
      bool shared = false;
      for(int i = 0; i < pci_device_count; i++) {
         pci_device_t *d = &pci_devices[i];
         if(d == device || !d->inst) continue;
         if(d->irq == device->irq) {
            shared = true;
            break;
         }
      }
      if(!shared) { // last user of line
         register_irq(device->irq, NULL);
         pic_mask(device->irq);
      }
      device->irq = 0;
      device->pin = 0;
   }
   if(device->port)
      kobj_release_ref(device->port);
   device->port = NULL;
}

void pci_handler(registers_t *regs, int index) {
   (void)regs;
   // todo: store list of devices per irq line
   for(int i = 0; i < pci_device_count; i++) {
      pci_device_t *device = &pci_devices[i];
      if(!device->inst || device->irq != index) continue;
      uint16_t status = pci_config_read32_dev(device, 0x4) >> 16;
      if(!(status & PCI_STATUS_INT)) continue; // no int
      pci_set_intx(device, false); // silence device until usermode handles int (ack)
      if(device->port) {
         if(port_signal((msg_port_t*)device->port->data, MSG_SIGNAL_IRQ) < 0)
            debug_printf("pci irq: signal not delivered yet\n");
      } else {
         debug_printf("pci irq: no port registered, device silenced\n");
      }
   }
}

kobj_handle_t pci_connect(process_t *process, uint16_t vendor, uint16_t device_id) {
   pci_device_t *device = pci_find_device(vendor, device_id);
   if(!device) {
      debug_printf("PCI connect failed: couldn't find device to map\n");
      return -1;
   }
   if(device->inst) {
      debug_printf("PCI connect failed: device is already claimed\n");
      return -1;
   }

   for(int i = 0; i < 6; i++) {
      device->bars[i].bar = 0;
      device->bars[i].size = 0;
      device->bars[i].type = PCI_BAR_NONE;
   }

   // get interrupt
   uint32_t int_w = pci_config_read32(device->bus, device->slot, device->func, 0x3C);
   uint8_t irq = int_w;
   uint8_t pin = int_w >> 8;
   if(pin == 0 || irq == 0 || irq >= 16) {
      // not supported
      irq = 0;
      pin = 0;
   } else if(get_irq_handler(irq) && get_irq_handler(irq) != &pci_handler) {
      debug_printf("irq conflict\n");
      return -1;
   }
   debug_printf("int: pin %u irq %i\n", pin, irq);

   // disable memory-space decode before probing
   uint32_t cmd = pci_config_read32(device->bus, device->slot, device->func, 0x04) & 0xFFFF; // ignore status bits

   pci_config_write32(device->bus, device->slot, device->func, 0x04, cmd & ~(PCI_CMD_IO | PCI_CMD_MMIO));

   // get BARs
   bool upper_half = false; // previous bar was the low half of a 64-bit memory bar
   for(int i = 0; i < 6; i++) {
      pci_device_bar_t *bar = &device->bars[i];
      uint8_t off = 0x10 + 0x4*i;
      uint32_t raw = pci_config_read32(device->bus, device->slot, device->func, off);

      if(upper_half) {
         // upper address of previous bar
         upper_half = false;
         bar->type = PCI_BAR_MEM64_HI;
         if(raw != 0) {
            debug_printf("pci_connect: bar %i above mem limit\n", i-1);
            device->bars[i-1].type = PCI_BAR_NONE;
         }
         continue;
      }

      uint32_t mask = (raw & 0x1) ? ~0x3u : ~0xFu; // io vs memory bar flag bits
      bar->bar = raw & mask;

      // read size
      pci_config_write32(device->bus, device->slot, device->func, off, 0xFFFFFFFF); // write all-ones
      uint32_t probe_size = pci_config_read32(device->bus, device->slot, device->func, off); // device returns size mask
      pci_config_write32(device->bus, device->slot, device->func, off, raw); // restore

      probe_size &= mask;
      if(raw & 0x1) probe_size |= 0xFFFF0000; // io bars may only implement the low 16 bits
      uint32_t size = probe_size ? ~probe_size + 1 : 0;
      if(size == 0) {
         debug_printf("bar %i has size 0\n", i);
         bar->bar = 0;
      }
      bar->size = size;

      if(size == 0)
         bar->type = PCI_BAR_NONE;
      else if(raw & 0x1)
         bar->type = PCI_BAR_IO;
      else
         bar->type = PCI_BAR_MEM;
      if(!(raw & 0x1) && ((raw >> 1) & 0x3) == 0x2) // 64bit mem bar, next is upper half addr
         upper_half = true;
   }

   // create kobj
   kobj_inst_t *inst = create_kobj_inst(KOBJ_PCI, device);
   if(!inst) {
      pci_config_write32(device->bus, device->slot, device->func, 0x04, cmd); // restore
      return -1;
   }

   kobj_handle_t h = process_acquire_kobj(process, inst, KOBJ_RIGHT_SAME);
   if(h < 0) {
      pci_config_write32(device->bus, device->slot, device->func, 0x04, cmd); // restore
      inst->stopped = true; // never started
      free_kobj_inst(inst);
      return -1;
   }
   device->inst = inst;
   
   // enable device - enable MMIO + ensure device starts with DMA and INTx disabled
   cmd = (cmd | PCI_CMD_MMIO | PCI_CMD_INTX_DISABLE) & ~PCI_CMD_DMA;
   pci_config_write32(device->bus, device->slot, device->func, 0x04, cmd);

   device->irq = irq;
   device->pin = pin;
   device->port = NULL;
   if(irq && get_irq_handler(irq) != &pci_handler)
      register_irq(irq, &pci_handler);

   return h;
}

bool pci_control(kobj_ref_t *ref, process_t *process, int operation, uint32_t arg, uint32_t *out) {
   (void)out;
   if(!(ref->rights & KOBJ_RIGHT_CONTROL)) return false;
   kobj_inst_t *inst = ref->inst;
   pci_device_t *device = inst->data;

   switch(operation) {
      case PCI_CTRL_DMA:
         if(inst->stopped) return false;
         uint32_t cmd = pci_config_read32(device->bus, device->slot, device->func, 0x04) & 0xFFFF;
         cmd = arg ? (cmd | PCI_CMD_DMA) : (cmd & ~PCI_CMD_DMA);
         pci_config_write32(device->bus, device->slot, device->func, 0x04, cmd);
         return true;
      case PCI_CTRL_IRQ_PORT: {
         if(inst->stopped || !device->irq) return false;
         // check handle
         kobj_ref_t *ref = process_get_kobj_type(process, (kobj_handle_t)arg, KOBJ_PORT);
         if(!ref) return false;
         if(((msg_port_t*)ref->inst->data)->owner != process) return false; // only owner can register port
         if(device->port)
            kobj_release_ref(device->port);

         device->port = ref->inst;
         kobj_add_ref(device->port);
         pci_set_intx(device, true);
         return true;
      }
      case PCI_CTRL_IRQ_ACK:
         if(inst->stopped || !device->port) return false;
         pci_set_intx(device, true);
         return true;
   }

   return false;
}

// clear mmio and dma enable flags
void pci_disable_device(pci_device_t *device) {
   uint32_t cmd = pci_config_read32(device->bus, device->slot, device->func, 0x04) & 0xFFFF;
   cmd &= ~(PCI_CMD_MMIO | PCI_CMD_DMA);
   pci_config_write32(device->bus, device->slot, device->func, 0x04, cmd);
}

void pci_stop(kobj_inst_t *inst) {
   pci_device_t *device = inst->data;
   pci_disable_device(device);
   pci_remove_handler(device);
}

void pci_free_inst(kobj_inst_t *inst) {
   pci_device_t *device = inst->data;
   device->inst = NULL;
}

pci_device_t *get_pci_devices(int *count) {
   *count = pci_device_count;
   return &pci_devices[0];
}
