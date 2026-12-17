// stacks.cpp

#include "cppu64.h"
#include <sched.h>
#include "spec.h"
#include "defs.h"


u64	dram_stack[SP_DRAM_STACK_SIZE64];
u64	schedule_stack[OS_SC_STACKSIZE/sizeof(u64)];
u64	idle_thread_stack[IDLE_STACKSIZE/sizeof(u64)];
u64	main_thread_stack[MAIN_STACKSIZE/sizeof(u64)];
u64	boot_stack[STACKSIZE/sizeof(u64)];
u64	audio_stack[AUDIO_STACKSIZE/sizeof(u64)];


