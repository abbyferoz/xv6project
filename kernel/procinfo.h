#ifndef PROCINFO_H
#define PROCINFO_H

#include "types.h"
#include "mlfq.h"
#include "procstate.h"

// Structure for exposing process information to user space
struct procinfo {
  int process_id;
  int process_state;
  int base_priority_level;
  int current_queue_level;
  int remaining_time_slice;
  uint64 total_cpu_time;
  uint64 queue_cpu_time[MLFQ_LEVELS];
  char process_name[PROCINFO_NAME_MAX];
};

#endif // PROCINFO_H