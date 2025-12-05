#include "mlfq.h"
#include "procstate.h"

// Saved register context for kernel context switches.
struct context {
  uint64 return_address;
  uint64 stack_pointer;

  // Callee-saved registers (preserved across function calls)
  uint64 s0;
  uint64 s1;
  uint64 s2;
  uint64 s3;
  uint64 s4;
  uint64 s5;
  uint64 s6;
  uint64 s7;
  uint64 s8;
  uint64 s9;
  uint64 s10;
  uint64 s11;
};

// Per-CPU state structure.
struct cpu {
  struct proc *current_process;     // Process currently executing on this CPU, or null.
  struct context switch_context;    // Context to switch to scheduler.
  int disable_interrupts_depth;     // Nesting depth of push_off() calls.
  int interrupts_enabled_flag;      // Were interrupts enabled before push_off()?
};

extern struct cpu cpus[NCPU];

// Trap frame for user-to-kernel transitions.
// Located in its own page just below the trampoline page in user page tables.
// Not directly mapped in kernel page tables.
// uservec in trampoline.S saves user registers here, then sets up kernel
// registers from kernel_stack_pointer, kernel_hart_id, kernel_page_table,
// and jumps to kernel_trap_handler.
// usertrapret() and userret in trampoline.S restore user registers from
// this frame, switch to user page table, and return to user space.
struct trapframe {
  /*   0 */ uint64 kernel_page_table;   // Kernel page table
  /*   8 */ uint64 kernel_stack_pointer; // Top of process's kernel stack
  /*  16 */ uint64 kernel_trap_handler;  // usertrap() function
  /*  24 */ uint64 program_counter;      // Saved user program counter
  /*  32 */ uint64 kernel_hart_id;       // Saved kernel thread pointer
  /*  40 */ uint64 return_address;
  /*  48 */ uint64 stack_pointer;
  /*  56 */ uint64 global_pointer;
  /*  64 */ uint64 thread_pointer;
  /*  72 */ uint64 temporary0;
  /*  80 */ uint64 temporary1;
  /*  88 */ uint64 temporary2;
  /*  96 */ uint64 saved0;
  /* 104 */ uint64 saved1;
  /* 112 */ uint64 argument0;
  /* 120 */ uint64 argument1;
  /* 128 */ uint64 argument2;
  /* 136 */ uint64 argument3;
  /* 144 */ uint64 argument4;
  /* 152 */ uint64 argument5;
  /* 160 */ uint64 argument6;
  /* 168 */ uint64 argument7;
  /* 176 */ uint64 saved2;
  /* 184 */ uint64 saved3;
  /* 192 */ uint64 saved4;
  /* 200 */ uint64 saved5;
  /* 208 */ uint64 saved6;
  /* 216 */ uint64 saved7;
  /* 224 */ uint64 saved8;
  /* 232 */ uint64 saved9;
  /* 240 */ uint64 saved10;
  /* 248 */ uint64 saved11;
  /* 256 */ uint64 temporary3;
  /* 264 */ uint64 temporary4;
  /* 272 */ uint64 temporary5;
  /* 280 */ uint64 temporary6;
};

// Per-process state structure
struct proc {
  struct spinlock process_lock;

  // These fields require p->process_lock to be held:
  enum procstate process_state;     // Current state of the process
  void *wait_channel;               // If non-zero, process is sleeping on this channel
  int terminated_flag;              // Non-zero if process has been killed
  int exit_status;                  // Status to return to parent's wait() call
  int process_id;                   // Process identifier

  // wait_lock must be held when accessing this:
  struct proc *parent_process;      // Parent process

  // Private process data (no lock required for these):
  uint64 kernel_stack_address;      // Virtual address of kernel stack
  uint64 memory_size;               // Size of process memory in bytes
  pagetable_t page_table;           // User page table
  struct trapframe *trap_frame;     // Data page for trampoline.S
  struct context execution_context; // Context to switch to for execution
  struct file *open_files[NOFILE];  // Array of open file descriptors
  struct inode *current_directory;  // Current working directory
  char process_name[16];            // Process name for debugging

  // MLFQ scheduler metadata (Week 1 scaffolding)
  int base_priority_level;
  int current_queue_level;
  int remaining_time_slice;
  uint64 total_cpu_time;
  uint64 queue_cpu_time[MLFQ_LEVELS];
  struct proc *next_in_queue;
};