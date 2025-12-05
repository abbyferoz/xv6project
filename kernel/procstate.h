#ifndef PROCSTATE_H
#define PROCSTATE_H

// Process state enumeration
enum procstate { 
  UNUSED,     // Process slot is free
  USED,       // Process slot is allocated
  SLEEPING,   // Process is waiting for an event
  RUNNABLE,   // Process is ready to run
  RUNNING,    // Process is currently executing
  ZOMBIE      // Process has terminated but not yet reaped
};

#endif // PROCSTATE_H