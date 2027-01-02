#ifndef API_KOBJ_H
#define API_KOBJ_H

typedef int handle_t;

typedef struct msg_handle_t {
   handle_t handle;
   uint32_t rights; // rights mask
   uint32_t flags; // MSG_HANDLE_MOVE
} msg_handle_t;

typedef enum {
   KOBJ_DMA,
   KOBJ_PCI, // pci device
   KOBJ_SHARED,
   KOBJ_FILE, // open file instance
   KOBJ_PORT, // msg port
   KOBJ_CHANNEL_CONN, // msg channel connection
   KOBJ_PROCESS, // allows handles to processes
   KOBJ_TIMER,
   KOBJ_WINDOW,
   KOBJ_NONE // must be at end
} kobj_type_t;

#define KOBJ_RIGHT_TRANSFER (1u<<0) // sent to other process
#define KOBJ_RIGHT_DUPLICATE (1u<<1) // dup within process
#define KOBJ_RIGHT_READ (1u<<2)
#define KOBJ_RIGHT_WRITE (1u<<3)
#define KOBJ_RIGHT_CONTROL (1u<<4) // hcontrol
#define KOBJ_RIGHT_SAME ((uint32_t)-1)

#endif
