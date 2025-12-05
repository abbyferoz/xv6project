#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "procinfo.h"
#include "vm.h"

// Exit system call handler
uint64
sys_exit(void)
{
  int exit_status;
  argint(0, &exit_status);
  kexit(exit_status);
  return 0;  // Not reached
}

// Get PID system call handler
uint64
sys_getpid(void)
{
  return myproc()->process_id;
}

// Fork system call handler
uint64
sys_fork(void)
{
  return kfork();
}

// Wait system call handler
uint64
sys_wait(void)
{
  uint64 status_address;
  argaddr(0, &status_address);
  return kwait(status_address);
}

// Sbrk system call handler
uint64
sys_sbrk(void)
{
  uint64 current_address;
  int allocation_type;
  int size;

  argint(0, &size);
  argint(1, &allocation_type);
  current_address = myproc()->memory_size;

  if(allocation_type == SBRK_EAGER || size < 0) {
    if(growproc(size) < 0) {
      return -1;
    }
  } else {
    // Lazy allocation: increase virtual size without allocating physical memory
    if(current_address + size < current_address)
      return -1;
    if(current_address + size > TRAPFRAME)
      return -1;
    myproc()->memory_size += size;
  }
  return current_address;
}

// Pause system call handler
uint64
sys_pause(void)
{
  int pause_ticks;
  uint start_ticks;

  argint(0, &pause_ticks);
  if(pause_ticks < 0)
    pause_ticks = 0;
  acquire(&tickslock);
  start_ticks = ticks;
  while(ticks - start_ticks < pause_ticks){
    if(killed(myproc())){
      release(&tickslock);
      return -1;
    }
    sleep(&ticks, &tickslock);
  }
  release(&tickslock);
  return 0;
}

// Kill system call handler
uint64
sys_kill(void)
{
  int target_pid;

  argint(0, &target_pid);
  return kkill(target_pid);
}

// Uptime system call handler
uint64
sys_uptime(void)
{
  uint current_ticks;

  acquire(&tickslock);
  current_ticks = ticks;
  release(&tickslock);
  return current_ticks;
}

// Get process information system call handler
uint64
sys_getprocinfo(void)
{
  int target_pid;
  uint64 user_buffer_address;
  struct procinfo process_info;

  argint(0, &target_pid);
  argaddr(1, &user_buffer_address);
  if(getprocinfo(target_pid, &process_info) < 0)
    return -1;
  if(copyout(myproc()->page_table, user_buffer_address, 
            (char*)&process_info, sizeof(process_info)) < 0)
    return -1;
  return 0;
}