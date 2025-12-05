#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "syscall.h"
#include "defs.h"

// Read a 64-bit value from user address space
int
fetchaddr(uint64 address, uint64 *value)
{
  struct proc *process = myproc();
  if(address >= process->memory_size || address+sizeof(uint64) > process->memory_size)
    return -1;
  if(copyin(process->page_table, (char *)value, address, sizeof(*value)) != 0)
    return -1;
  return 0;
}

// Read a null-terminated string from user address space
int
fetchstr(uint64 address, char *buffer, int max_length)
{
  struct proc *process = myproc();
  if(copyinstr(process->page_table, buffer, address, max_length) < 0)
    return -1;
  return strlen(buffer);
}

// Get raw system call argument by index
static uint64
argraw(int argument_index)
{
  struct proc *process = myproc();
  switch (argument_index) {
  case 0:
    return process->trap_frame->argument0;
  case 1:
    return process->trap_frame->argument1;
  case 2:
    return process->trap_frame->argument2;
  case 3:
    return process->trap_frame->argument3;
  case 4:
    return process->trap_frame->argument4;
  case 5:
    return process->trap_frame->argument5;
  }
  panic("argraw");
  return -1;
}

// Get integer system call argument
void
argint(int argument_index, int *value)
{
  *value = argraw(argument_index);
}

// Get pointer system call argument
void
argaddr(int argument_index, uint64 *value)
{
  *value = argraw(argument_index);
}

// Get string system call argument
int
argstr(int argument_index, char *buffer, int max_length)
{
  uint64 address;
  argaddr(argument_index, &address);
  return fetchstr(address, buffer, max_length);
}

// System call handler prototypes
extern uint64 sys_fork(void);
extern uint64 sys_exit(void);
extern uint64 sys_wait(void);
extern uint64 sys_pipe(void);
extern uint64 sys_read(void);
extern uint64 sys_kill(void);
extern uint64 sys_exec(void);
extern uint64 sys_fstat(void);
extern uint64 sys_chdir(void);
extern uint64 sys_dup(void);
extern uint64 sys_getpid(void);
extern uint64 sys_sbrk(void);
extern uint64 sys_pause(void);
extern uint64 sys_uptime(void);
extern uint64 sys_open(void);
extern uint64 sys_write(void);
extern uint64 sys_mknod(void);
extern uint64 sys_unlink(void);
extern uint64 sys_link(void);
extern uint64 sys_mkdir(void);
extern uint64 sys_close(void);
extern uint64 sys_getprocinfo(void);

// System call dispatch table
static uint64 (*syscall_handlers[])(void) = {
[SYS_fork]          sys_fork,
[SYS_exit]          sys_exit,
[SYS_wait]          sys_wait,
[SYS_pipe]          sys_pipe,
[SYS_read]          sys_read,
[SYS_kill]          sys_kill,
[SYS_exec]          sys_exec,
[SYS_fstat]         sys_fstat,
[SYS_chdir]         sys_chdir,
[SYS_dup]           sys_dup,
[SYS_getpid]        sys_getpid,
[SYS_sbrk]          sys_sbrk,
[SYS_pause]         sys_pause,
[SYS_uptime]        sys_uptime,
[SYS_open]          sys_open,
[SYS_write]         sys_write,
[SYS_mknod]         sys_mknod,
[SYS_unlink]        sys_unlink,
[SYS_link]          sys_link,
[SYS_mkdir]         sys_mkdir,
[SYS_close]         sys_close,
[SYS_getprocinfo]   sys_getprocinfo,
};

// System call entry point
void
syscall(void)
{
  int syscall_number;
  struct proc *process = myproc();

  syscall_number = process->trap_frame->argument7;
  if(syscall_number > 0 && syscall_number < NELEM(syscall_handlers) 
     && syscall_handlers[syscall_number]) {
    // Call system call handler and store return value
    process->trap_frame->argument0 = syscall_handlers[syscall_number]();
  } else {
    printf("%d %s: unknown system call %d\n",
            process->process_id, process->process_name, syscall_number);
    process->trap_frame->argument0 = -1;
  }
}