#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "defs.h"
#include "proc.h"
#include "procinfo.h"

// Time quanta for each MLFQ level (in timer ticks)
static const int mlfq_time_quanta[MLFQ_LEVELS] = {4, 8, 16, 32};

// Queue structure for MLFQ scheduler
struct proc_queue {
  struct proc *head;
  struct proc *tail;
};

// Global MLFQ scheduler state
struct mlfq_state {
  struct proc_queue queues[MLFQ_LEVELS];
};

static struct mlfq_state mlfq_scheduler;

// Initialize a single MLFQ queue
static void
mlfq_queue_init(struct proc_queue *queue)
{
  queue->head = 0;
  queue->tail = 0;
}

// Initialize all MLFQ queues
static void
mlfq_init(void)
{
  for(int level = 0; level < MLFQ_LEVELS; level++) {
    mlfq_queue_init(&mlfq_scheduler.queues[level]);
  }
}

// Add a process to the specified MLFQ queue level
static __attribute__((unused)) void
mlfq_enqueue(struct proc *process, int queue_level)
{
  struct proc_queue *queue = &mlfq_scheduler.queues[queue_level];
  process->next_in_queue = 0;
  if(queue->tail) {
    queue->tail->next_in_queue = process;
  } else {
    queue->head = process;
  }
  queue->tail = process;
}

// Remove and return a process from the specified MLFQ queue level
static __attribute__((unused)) struct proc *
mlfq_dequeue(int queue_level)
{
  struct proc_queue *queue = &mlfq_scheduler.queues[queue_level];
  struct proc *process = queue->head;
  if(process) {
    queue->head = process->next_in_queue;
    if(queue->head == 0)
      queue->tail = 0;
    process->next_in_queue = 0;
  }
  return process;
}

// Reset MLFQ metadata for a process to default values
static void
mlfq_reset_process(struct proc *process)
{
  process->base_priority_level = MLFQ_DEFAULT_PRIORITY;
  process->current_queue_level = MLFQ_DEFAULT_LEVEL;
  process->remaining_time_slice = mlfq_time_quanta[MLFQ_DEFAULT_LEVEL];
  process->total_cpu_time = 0;
  memset(process->queue_cpu_time, 0, sizeof(process->queue_cpu_time));
  process->next_in_queue = 0;
}

struct cpu cpus[NCPU];
struct proc process_table[NPROC];
struct proc *initial_process;

int next_process_id = 1;
struct spinlock process_id_lock;

extern void forkret(void);
static void free_process(struct proc *process);
extern char trampoline[]; // Defined in trampoline.S

// Lock to coordinate wakeups of waiting parents
// Must be acquired before any process lock
struct spinlock wait_lock;

// Allocate and map kernel stacks for all processes
void
proc_mapstacks(pagetable_t kernel_page_table)
{
  struct proc *process;
  
  for(process = process_table; process < &process_table[NPROC]; process++) {
    char *physical_address = kalloc();
    if(physical_address == 0)
      panic("kalloc");
    uint64 virtual_address = KSTACK((int) (process - process_table));
    kvmmap(kernel_page_table, virtual_address, (uint64)physical_address, 
           PGSIZE, PTE_R | PTE_W);
  }
}

// Initialize the process table
void
procinit(void)
{
  struct proc *process;
  
  initlock(&process_id_lock, "nextpid");
  initlock(&wait_lock, "wait_lock");
  for(process = process_table; process < &process_table[NPROC]; process++) {
      initlock(&process->process_lock, "proc");
      process->process_state = UNUSED;
      process->kernel_stack_address = KSTACK((int) (process - process_table));
  }
  mlfq_init();
}

// Return current CPU ID (interrupts must be disabled)
int
cpuid()
{
  int id = r_tp();
  return id;
}

// Return the CPU structure for the current CPU
struct cpu*
mycpu(void)
{
  int id = cpuid();
  struct cpu *cpu = &cpus[id];
  return cpu;
}

// Return the currently executing process, or null if none
struct proc*
myproc(void)
{
  push_off();
  struct cpu *cpu = mycpu();
  struct proc *process = cpu->current_process;
  pop_off();
  return process;
}

// Allocate a new unique process ID
int
allocpid()
{
  int pid;
  
  acquire(&process_id_lock);
  pid = next_process_id;
  next_process_id = next_process_id + 1;
  release(&process_id_lock);

  return pid;
}

// Allocate and initialize a process table entry
static struct proc*
allocproc(void)
{
  struct proc *process;

  for(process = process_table; process < &process_table[NPROC]; process++) {
    acquire(&process->process_lock);
    if(process->process_state == UNUSED) {
      goto found;
    } else {
      release(&process->process_lock);
    }
  }
  return 0;

found:
  process->process_id = allocpid();
  process->process_state = USED;
  mlfq_reset_process(process);

  // Allocate trap frame page
  if((process->trap_frame = (struct trapframe *)kalloc()) == 0){
    free_process(process);
    release(&process->process_lock);
    return 0;
  }

  // Create empty user page table
  process->page_table = proc_pagetable(process);
  if(process->page_table == 0){
    free_process(process);
    release(&process->process_lock);
    return 0;
  }

  // Set up execution context to start at forkret
  memset(&process->execution_context, 0, sizeof(process->execution_context));
  process->execution_context.return_address = (uint64)forkret;
  process->execution_context.stack_pointer = process->kernel_stack_address + PGSIZE;

  return process;
}

// Free all resources associated with a process
static void
free_process(struct proc *process)
{
  if(process->trap_frame)
    kfree((void*)process->trap_frame);
  process->trap_frame = 0;
  if(process->page_table)
    proc_freepagetable(process->page_table, process->memory_size);
  process->page_table = 0;
  process->memory_size = 0;
  process->process_id = 0;
  process->parent_process = 0;
  process->process_name[0] = 0;
  process->wait_channel = 0;
  process->terminated_flag = 0;
  process->exit_status = 0;
  mlfq_reset_process(process);
  process->process_state = UNUSED;
}

// Create a user page table for a process
pagetable_t
proc_pagetable(struct proc *process)
{
  pagetable_t page_table;

  // Create empty page table
  page_table = uvmcreate();
  if(page_table == 0)
    return 0;

  // Map trampoline code at highest user virtual address
  if(mappages(page_table, TRAMPOLINE, PGSIZE,
              (uint64)trampoline, PTE_R | PTE_X) < 0){
    uvmfree(page_table, 0);
    return 0;
  }

  // Map trap frame page below trampoline
  if(mappages(page_table, TRAPFRAME, PGSIZE,
              (uint64)(process->trap_frame), PTE_R | PTE_W) < 0){
    uvmunmap(page_table, TRAMPOLINE, 1, 0);
    uvmfree(page_table, 0);
    return 0;
  }

  return page_table;
}

// Free a process page table and associated physical memory
void
proc_freepagetable(pagetable_t page_table, uint64 size)
{
  uvmunmap(page_table, TRAMPOLINE, 1, 0);
  uvmunmap(page_table, TRAPFRAME, 1, 0);
  uvmfree(page_table, size);
}

// Set up the first user process
void
userinit(void)
{
  struct proc *process;

  process = allocproc();
  initial_process = process;
  
  process->current_directory = namei("/");
  process->process_state = RUNNABLE;

  release(&process->process_lock);
}

// Grow or shrink process memory
int
growproc(int size_change)
{
  uint64 current_size;
  struct proc *process = myproc();

  current_size = process->memory_size;
  if(size_change > 0){
    if(current_size + size_change > TRAPFRAME) {
      return -1;
    }
    if((current_size = uvmalloc(process->page_table, current_size, 
                               current_size + size_change, PTE_W)) == 0) {
      return -1;
    }
  } else if(size_change < 0){
    current_size = uvmdealloc(process->page_table, current_size, 
                             current_size + size_change);
  }
  process->memory_size = current_size;
  return 0;
}

// Create a new process by forking the current process
int
kfork(void)
{
  int i, pid;
  struct proc *child_process;
  struct proc *parent_process = myproc();

  // Allocate process table entry
  if((child_process = allocproc()) == 0){
    return -1;
  }

  // Copy parent's memory to child
  if(uvmcopy(parent_process->page_table, child_process->page_table, 
             parent_process->memory_size) < 0){
    free_process(child_process);
    release(&child_process->process_lock);
    return -1;
  }
  child_process->memory_size = parent_process->memory_size;

  // Copy saved user registers
  *(child_process->trap_frame) = *(parent_process->trap_frame);

  // Set return value for child
  child_process->trap_frame->argument0 = 0;

  // Increment reference counts on open files
  for(i = 0; i < NOFILE; i++)
    if(parent_process->open_files[i])
      child_process->open_files[i] = filedup(parent_process->open_files[i]);
  child_process->current_directory = idup(parent_process->current_directory);

  safestrcpy(child_process->process_name, parent_process->process_name, 
             sizeof(parent_process->process_name));

  pid = child_process->process_id;

  release(&child_process->process_lock);

  // Set parent relationship
  acquire(&wait_lock);
  child_process->parent_process = parent_process;
  release(&wait_lock);

  // Mark as runnable
  acquire(&child_process->process_lock);
  child_process->process_state = RUNNABLE;
  release(&child_process->process_lock);

  return pid;
}

// Reassign children of exiting process to init process
void
reparent(struct proc *parent)
{
  struct proc *child;

  for(child = process_table; child < &process_table[NPROC]; child++){
    if(child->parent_process == parent){
      child->parent_process = initial_process;
      wakeup(initial_process);
    }
  }
}

// Terminate the current process
void
kexit(int exit_status)
{
  struct proc *process = myproc();

  if(process == initial_process)
    panic("init exiting");

  // Close all open files
  for(int fd = 0; fd < NOFILE; fd++){
    if(process->open_files[fd]){
      struct file *file = process->open_files[fd];
      fileclose(file);
      process->open_files[fd] = 0;
    }
  }

  begin_op();
  iput(process->current_directory);
  end_op();
  process->current_directory = 0;

  acquire(&wait_lock);

  // Reassign children to init
  reparent(process);

  // Wake up waiting parent
  wakeup(process->parent_process);
  
  acquire(&process->process_lock);

  process->exit_status = exit_status;
  process->process_state = ZOMBIE;

  release(&wait_lock);

  // Jump to scheduler
  sched();
  panic("zombie exit");
}

// Wait for a child process to exit
int
kwait(uint64 status_address)
{
  struct proc *child;
  int has_children, pid;
  struct proc *parent = myproc();

  acquire(&wait_lock);

  for(;;){
    // Scan for exited children
    has_children = 0;
    for(child = process_table; child < &process_table[NPROC]; child++){
      if(child->parent_process == parent){
        acquire(&child->process_lock);

        has_children = 1;
        if(child->process_state == ZOMBIE){
          // Found terminated child
          pid = child->process_id;
          if(status_address != 0 && copyout(parent->page_table, status_address, 
                                          (char *)&child->exit_status,
                                          sizeof(child->exit_status)) < 0) {
            release(&child->process_lock);
            release(&wait_lock);
            return -1;
          }
          free_process(child);
          release(&child->process_lock);
          release(&wait_lock);
          return pid;
        }
        release(&child->process_lock);
      }
    }

    // No children to wait for
    if(!has_children || terminated(parent)){
      release(&wait_lock);
      return -1;
    }
    
    // Wait for child to exit
    sleep(parent, &wait_lock);
  }
}

// CPU scheduler
void
scheduler(void)
{
  struct proc *process;
  struct cpu *cpu = mycpu();

  cpu->current_process = 0;
  for(;;){
    // Enable interrupts temporarily to avoid deadlock
    intr_on();
    intr_off();

    int found_runnable = 0;
    for(process = process_table; process < &process_table[NPROC]; process++) {
      acquire(&process->process_lock);
      if(process->process_state == RUNNABLE) {
        // Switch to chosen process
        process->process_state = RUNNING;
        cpu->current_process = process;
        swtch(&cpu->switch_context, &process->execution_context);

        // Process yielded or blocked
        cpu->current_process = 0;
        found_runnable = 1;
      }
      release(&process->process_lock);
    }
    if(found_runnable == 0) {
      // No runnable processes; wait for interrupt
      asm volatile("wfi");
    }
  }
}

// Switch to scheduler context
void
sched(void)
{
  int saved_interrupt_state;
  struct proc *process = myproc();

  if(!holding(&process->process_lock))
    panic("sched p->lock");
  if(mycpu()->disable_interrupts_depth != 1)
    panic("sched locks");
  if(process->process_state == RUNNING)
    panic("sched RUNNING");
  if(intr_get())
    panic("sched interruptible");

  saved_interrupt_state = mycpu()->interrupts_enabled_flag;
  swtch(&process->execution_context, &mycpu()->switch_context);
  mycpu()->interrupts_enabled_flag = saved_interrupt_state;
}

// Yield CPU to scheduler
void
yield(void)
{
  struct proc *process = myproc();
  acquire(&process->process_lock);
  process->process_state = RUNNABLE;
  sched();
  release(&process->process_lock);
}

// First return from fork in child process
void
forkret(void)
{
  extern char userret[];
  static int first_call = 1;
  struct proc *process = myproc();

  // Release lock held by scheduler
  release(&process->process_lock);

  if (first_call) {
    // Initialize file system (must run in process context)
    fsinit(ROOTDEV);

    first_call = 0;
    __sync_synchronize();

    // Execute init program
    process->trap_frame->argument0 = kexec("/init", (char *[]){ "/init", 0 });
    if (process->trap_frame->argument0 == -1) {
      panic("exec");
    }
  }

  // Return to user space
  prepare_return();
  uint64 page_table_register = MAKE_SATP(process->page_table);
  uint64 userret_address = TRAMPOLINE + (userret - trampoline);
  ((void (*)(uint64))userret_address)(page_table_register);
}

// Sleep on a wait channel
void
sleep(void *channel, struct spinlock *lock)
{
  struct proc *process = myproc();
  
  acquire(&process->process_lock);
  release(lock);

  // Sleep
  process->wait_channel = channel;
  process->process_state = SLEEPING;

  sched();

  // Clean up after wakeup
  process->wait_channel = 0;

  release(&process->process_lock);
  acquire(lock);
}

// Wake up all processes sleeping on a channel
void
wakeup(void *channel)
{
  struct proc *process;

  for(process = process_table; process < &process_table[NPROC]; process++) {
    if(process != myproc()){
      acquire(&process->process_lock);
      if(process->process_state == SLEEPING && process->wait_channel == channel) {
        process->process_state = RUNNABLE;
      }
      release(&process->process_lock);
    }
  }
}

// Kill a process by PID
int
kkill(int pid)
{
  struct proc *process;

  for(process = process_table; process < &process_table[NPROC]; process++){
    acquire(&process->process_lock);
    if(process->process_id == pid){
      process->terminated_flag = 1;
      if(process->process_state == SLEEPING){
        // Wake sleeping process
        process->process_state = RUNNABLE;
      }
      release(&process->process_lock);
      return 0;
    }
    release(&process->process_lock);
  }
  return -1;
}

// Get process information for user space
int
getprocinfo(int pid, struct procinfo *info)
{
  struct proc *process;
  struct procinfo snapshot;

  if(info == 0)
    return -1;

  memset(&snapshot, 0, sizeof(snapshot));

  for(process = process_table; process < &process_table[NPROC]; process++){
    acquire(&process->process_lock);
    if(process->process_id == pid && process->process_state != UNUSED){
      snapshot.process_id = process->process_id;
      snapshot.process_state = process->process_state;
      snapshot.base_priority_level = process->base_priority_level;
      snapshot.current_queue_level = process->current_queue_level;
      snapshot.remaining_time_slice = process->remaining_time_slice;
      snapshot.total_cpu_time = process->total_cpu_time;
      for(int i = 0; i < MLFQ_LEVELS; i++)
        snapshot.queue_cpu_time[i] = process->queue_cpu_time[i];
      safestrcpy(snapshot.process_name, process->process_name, PROCINFO_NAME_MAX);
      release(&process->process_lock);
      *info = snapshot;
      return 0;
    }
    release(&process->process_lock);
  }

  return -1;
}

void
setkilled(struct proc *process)
{
  acquire(&process->process_lock);
  process->terminated_flag = 1;
  release(&process->process_lock);
}

int
killed(struct proc *process)
{
  int killed_status;
  
  acquire(&process->process_lock);
  killed_status = process->terminated_flag;
  release(&process->process_lock);
  return killed_status;
}

// Copy data to either user or kernel address
int
either_copyout(int user_destination, uint64 destination, void *source, uint64 length)
{
  struct proc *process = myproc();
  if(user_destination){
    return copyout(process->page_table, destination, source, length);
  } else {
    memmove((char *)destination, source, length);
    return 0;
  }
}

// Copy data from either user or kernel address
int
either_copyin(void *destination, int user_source, uint64 source, uint64 length)
{
  struct proc *process = myproc();
  if(user_source){
    return copyin(process->page_table, destination, source, length);
  } else {
    memmove(destination, (char*)source, length);
    return 0;
  }
}

// Debug function to dump process table
void
procdump(void)
{
  static char *state_names[] = {
  [UNUSED]    "unused",
  [USED]      "used",
  [SLEEPING]  "sleep ",
  [RUNNABLE]  "runble",
  [RUNNING]   "run   ",
  [ZOMBIE]    "zombie"
  };
  struct proc *process;
  char *state;

  printf("\n");
  for(process = process_table; process < &process_table[NPROC]; process++){
    if(process->process_state == UNUSED)
      continue;
    if(process->process_state >= 0 && process->process_state < NELEM(state_names) 
       && state_names[process->process_state])
      state = state_names[process->process_state];
    else
      state = "???";
    printf("%d %s %s", process->process_id, state, process->process_name);
    printf("\n");
  }
}