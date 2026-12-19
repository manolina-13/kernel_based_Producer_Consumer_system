#ifndef PC_COMMON_H
#define PC_COMMON_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <sys/ioctl.h>
#include <stdint.h>
#endif

#define DEVICE_NAME "pc_buffer"
#define CLASS_NAME  "pc_class"
#define PROC_NAME   "pc_status"

#define MAX_BUF_SIZE 32

struct pc_item {
    int id;
    int value;
    int producer_id;
};

struct pc_stats {
    int capacity;
    int count;
    int head;
    int tail;
    unsigned long total_produced;
    unsigned long total_consumed;
    unsigned long prod_waits;
    unsigned long cons_waits;
    int active_prod_waiters;
    int active_cons_waiters;
    struct pc_item buffer[MAX_BUF_SIZE];
};

#define PC_IOC_MAGIC     'P'
#define PC_IOC_GET_STATS _IOR(PC_IOC_MAGIC, 1, struct pc_stats)
#define PC_IOC_RESET     _IO(PC_IOC_MAGIC, 2)

#endif
