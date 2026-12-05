; calls cmain()
; used to ensure jumping to kernel_start calls cmain
; sets up videomode, surface_boot & e820_table_boot in memory

jmp start_32

global start_32
start_32:
   mov [videomode], eax
   mov [surface_boot], ebx
   mov [e820_table_boot], ecx
   extern cmain
   call cmain

global videomode
videomode dd 0

; pointers
global surface_boot
surface_boot dd 0

global e820_table_boot
e820_table_boot dd 0