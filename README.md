## f3sys

custom 32-bit x86 OS project in C and ASM

<img width="49%" src="https://felixt.github.io/img/OS8.png">

targets i686 (single core)

### features

- Multitasking, per process threads
- FAT16 support, VFS
- GUI & Window manager
- Demand paging of process heaps
- ELF32 loader
- BMP viewer & editor, text editor, file manager, task manager, clock & shell
- f3basic script interpreter
- User mode ui/widget & dialog libraries
- Anonymous pipes
- Futexes (private + cross process via shared memory)
- Shared memory
- PCI driver and privileged usermode network driver (RTL8139)
- Kernel objects & handles, kernel threads
- Message passing IPC: sync + async with queues, handle passing on sync calls

### build on mac/linux

Compile and run script:

`bash make.sh`

This command recompiles the kernel and usermode programs, creates hard drive image **hd.bin**, and runs this in QEMU.

Required packages (via brew / apt):

- i686-elf-gcc
- i686-elf-binutils
- dosfstools
- qemu
- nasm
- mtools

Note: most linux distros package i686-linux-gnu-* instead of i686-elf-*.

make_run.sh assumes vmnet-shared (macos specific) but this should support tap on linux etc - GATEWAY_IP & LOCAL_IP in usr/device/net/ethernet.h need to be updated manually until DHCP is added.

### build on windows

Use WSL to build, then run with a windows QEMU binary

Graphics performance seems best using `-display gtk`

### hot reload usrmode/hd

`bash usr/make.sh && bash make_hd.sh`

### architecture

#### boot

Stage 0 bootloader loads and jumps to stage 1 bootloader. VESA video mode is set, system is switched to 32 bit protected mode, kernel is loaded to 0x100000 then jumped to.

Kernel init sequence (cmain) sets up core kernel subsystems and enables task switching.

#### memory

##### physical

0x100000 - 0x388000: reserved for kernel (kernel binary, boot + double fault stacks, heap allocator, kernel page tables)

0x1000000 - end of usable memory: unified kernel/user heap (maximum 752mb)

##### virtual

vm is tracked by the kernel via `vm_region_t` objects

0x100000 - 0x388000: kernel (identity mapped)

[0x388000 - 0xA0000000: may be used by elf loaded programs]

0xA0000000 - 0xB0000000: general process vmem (mapped handles, window framebuffers)

0xB0000000 - 0xB1000000: stacks for process threads

0xB1000000 - 0xB2000000: sbrk / legacy heap (demand paged)

0xB2000000 - 0xC0000000: vm_alloc / heap backed anonymous regions (demand paged)

0xC0000000 - 0xF0000000: kmem / kernel view of physical memory from 0x0

0xF0000000 - 0xFF000000: vm_kalloc / kernel anonymous regions (used for screen framebuffer)

#### kernel

f3sys implements a monolithic, interrupt driven graphical kernel.

interrupts.c includes handlers for timer, PS/2 keyboard, PS/2 mouse and software interrupts.

Preemptive multitasking utilises the timer, implementing a round robin scheduler as well as supporting a yield syscall.

Tasks are loaded from ELF32 binaries. I/O (e.g. keypress, mouse move) is processed by the window manager's event thread and surfaced to applications via callbacks on the main thread. These are queued if the application is already in a callback/subroutine, functioning as an event loop.

Tasks interact with kernel subsystems via syscalls, available calls are defined in api.h.

File I/O uses a kernel FAT16 driver which reads from an HDD using ATA PIO mode, backed by a block cache. User mode filesystem access is done via a VFS using modern UNIX style syscalls (openat, read, write, close). Reads and writes can yield during execution to avoid blocking kernel processing.

Note: syscalls are not aimed to be POSIX compliant or stable.

Networking drivers live in userland and support RTL8139.

#### usermode

Low level kernel calls are implemented in usr/prog.h.

Higher level libraries exist for file I/O (stdio.h) and malloc/free (stdlib.h).

A UI library provides widgets, along with a 'dialog' api for commonly used modals (message box, input dialog, file picker, colour picker).
