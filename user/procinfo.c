#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/procinfo.h"
#include "user/user.h"

// Convert process state enum to readable string
static char *
state_to_string(int state)
{
  static char *state_strings[] = {
    [UNUSED]   "unused",
    [USED]     "used",
    [SLEEPING] "sleep",
    [RUNNABLE] "runnable",
    [RUNNING]  "running",
    [ZOMBIE]   "zombie"
  };

  if(state >= 0 && state < (int)(sizeof(state_strings)/sizeof(state_strings[0])) 
     && state_strings[state])
    return state_strings[state];
  return "unknown";
}

// Print queue CPU time statistics
static void
print_queue_statistics(struct procinfo *info)
{
  printf("  Total CPU time: %d ticks\n", (int)info->total_cpu_time);
  for(int queue_level = 0; queue_level < MLFQ_LEVELS; queue_level++) {
    printf("    Queue %d: %d ticks\n", queue_level, 
           (int)info->queue_cpu_time[queue_level]);
  }
}

// Main function for procinfo user program
int
main(int argc, char *argv[])
{
  struct procinfo process_info;
  int target_pid;

  if(argc > 2){
    fprintf(2, "Usage: procinfo [pid]\n");
    exit(1);
  }

  if(argc == 2){
    target_pid = atoi(argv[1]);
  } else {
    target_pid = getpid();
  }

  if(getprocinfo(target_pid, &process_info) < 0){
    fprintf(2, "procinfo: Cannot inspect process %d\n", target_pid);
    exit(1);
  }

  printf("Process Information (PID=%d, Name=%s)\n", 
         process_info.process_id, process_info.process_name);
  printf("  State: %s\n", state_to_string(process_info.process_state));
  printf("  Base Priority: %d  Current Queue: %d  Time Budget: %d\n",
         process_info.base_priority_level, process_info.current_queue_level, 
         process_info.remaining_time_slice);
  print_queue_statistics(&process_info);

  exit(0);
}