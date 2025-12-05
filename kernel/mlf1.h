#ifndef MLFQ_H
#define MLFQ_H

// Number of priority levels in the Multi-Level Feedback Queue scheduler.
#define MLFQ_LEVELS 4

// Default queue level assigned to newly created processes.
#define MLFQ_DEFAULT_LEVEL 0

// Default base priority used when resetting or boosting a process.
#define MLFQ_DEFAULT_PRIORITY 0

// Maximum length for process names (including null terminator) when copied to user space.
#define PROCINFO_NAME_MAX 16

#endif // MLFQ_H