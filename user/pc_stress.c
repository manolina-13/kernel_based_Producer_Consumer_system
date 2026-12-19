#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <time.h>
#include "pc_common.h"

static int fd;
static int items_per_prod;
static int total_to_consume;
static pthread_mutex_t c_lock = PTHREAD_MUTEX_INITIALIZER;
static int consumed_so_far = 0;

static void *stress_prod(void *arg)
{
    int id = *(int *)arg;
    for (int i = 0; i < items_per_prod; i++) {
        struct pc_item item = { .id = i + 1, .value = (i % 90) + 10, .producer_id = id };
        if (write(fd, &item, sizeof(item)) != sizeof(item)) break;
    }
    return NULL;
}

static void *stress_cons(void *arg)
{
    (void)arg;
    struct pc_item item;
    while (1) {
        pthread_mutex_lock(&c_lock);
        if (consumed_so_far >= total_to_consume) {
            pthread_mutex_unlock(&c_lock);
            break;
        }
        consumed_so_far++;
        pthread_mutex_unlock(&c_lock);
        if (read(fd, &item, sizeof(item)) != sizeof(item)) break;
    }
    return NULL;
}

int main(int argc, char *argv[])
{
    int np = (argc > 1) ? atoi(argv[1]) : 4;
    int nc = (argc > 2) ? atoi(argv[2]) : 4;
    items_per_prod = (argc > 3) ? atoi(argv[3]) : 10000;
    total_to_consume = np * items_per_prod;

    fd = open("/dev/" DEVICE_NAME, O_RDWR);
    if (fd < 0) { perror("open"); return 1; }
    ioctl(fd, PC_IOC_RESET);

    pthread_t pt[32], ct[32];
    int ids[32];
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    for (int i = 0; i < np; i++) { ids[i] = i; pthread_create(&pt[i], NULL, stress_prod, &ids[i]); }
    for (int i = 0; i < nc; i++) { pthread_create(&ct[i], NULL, stress_cons, NULL); }
    for (int i = 0; i < np; i++) pthread_join(pt[i], NULL);
    for (int i = 0; i < nc; i++) pthread_join(ct[i], NULL);

    clock_gettime(CLOCK_MONOTONIC, &t1);
    double sec = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;

    struct pc_stats st;
    ioctl(fd, PC_IOC_GET_STATS, &st);
    printf("Config: %dP / %dC | Buffer=%d | Items=%d\n", np, nc, st.capacity, total_to_consume);
    printf("Time: %.4f s | Throughput: %.0f items/sec\n", sec, total_to_consume / sec);
    printf("Produced: %lu | Consumed: %lu | ProdWaits: %lu | ConsWaits: %lu\n",
           st.total_produced, st.total_consumed, st.prod_waits, st.cons_waits);

    close(fd);
    return 0;
}
