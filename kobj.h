#ifndef KOBJ_H
#define KOBJ_H

#include <stdbool.h>
#include <stdint.h>

#include "lib/api/kobj.h"

// resources/objects that the kernel knows how to handle

typedef int kobj_handle_t; // bits 0-15: index into process->kobj[], bits 16-30: checkbits (low 15 bits of ref uid)

#define KOBJ_HANDLE_INDEX(h) ((h) & 0xFFFF)
#define KOBJ_HANDLE_CHECK(uid) ((uid) & 0x7FFF) // bit 31 is clear so handles remain non negative

#define KOBJ_HANDLE_MAKE(h, uid) (h | (KOBJ_HANDLE_CHECK(uid) << 16))
#define KOBJ_HANDLE_VALID(h, uid) (((uint32_t)h>>16)==(KOBJ_HANDLE_CHECK(uid)))

typedef struct kobj_mapping_t {
    uint32_t paddr;
    uint32_t size;
    bool no_cache; // true for MMIO
} kobj_mapping_t;

typedef struct kobj_inst_t kobj_inst_t;
typedef struct kobj_ref_t kobj_ref_t;
typedef struct process_t process_t;

typedef struct kobj_t {
    kobj_type_t type;
    uint32_t default_rights; // rights can only shrink
    
    bool (*connect_func)(kobj_ref_t *ref, process_t *process); // called when duplicating handle
    void (*stop_func)(kobj_inst_t *inst); // disable device (before resources are free'd) - called when last handle is closed (guaranteed to be before free_func)
    void (*close_func)(kobj_ref_t *ref, process_t *process, bool ending); // called when a ref is closed (ending = closing as process is ending)
    void (*free_func)(kobj_inst_t *inst); // called when last ref is closed
    bool (*map_func)(kobj_inst_t *inst, int index, kobj_mapping_t *mapping);
    bool (*control_func)(kobj_ref_t *ref, process_t *process, int operation, uint32_t arg, uint32_t *out);
} kobj_t;

typedef struct kobj_inst_t {
    uint32_t uid;
    const kobj_t *obj;
    void *data;
    int ref_count; // total references, ie including mappings & internals ref. 0 -> free_func
    int handle_count; // open handles. 0 -> stop_func
    bool stopped; // stop_func sent
} kobj_inst_t;

typedef struct kobj_ref_t {
    uint32_t uid;
    kobj_inst_t *inst;
    void *data; // per user data
    uint32_t rights;
} kobj_ref_t;

kobj_inst_t *create_kobj_inst(kobj_type_t type, void *data);
kobj_ref_t *create_kobj_ref(kobj_inst_t *inst, uint32_t rights); // reference to an instance
void free_kobj_inst(kobj_inst_t *inst);
void kobj_add_ref(kobj_inst_t *inst); // increment ref count
void kobj_release_ref(kobj_inst_t *inst); // decrease ref count + free inst if last ref

bool kobj_release(kobj_ref_t *ref, void *process, bool ending);

#endif