#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <pthread.h>
#include <ncurses.h>
#include <time.h>
#include "pc_common.h"

#define NUM_PRODUCERS 4
#define NUM_CONSUMERS 4
#define LOG_LINES     6

typedef enum { STATE_PAUSED, STATE_RUNNING, STATE_BLOCKED } worker_state_t;

struct worker_info {
    int id;
    unsigned long count;
    int last_item_id;
    int last_value;
    worker_state_t state;
};

static int fd = -1;
static volatile int keep_running = 1;
static volatile int workers_active = 1;
static volatile int prod_delay_ms = 500;
static volatile int cons_delay_ms = 500;
static const char *mode_name = "BALANCED (4P @ 500ms, 4C @ 500ms)";

static pthread_t prod_tids[NUM_PRODUCERS];
static pthread_t cons_tids[NUM_CONSUMERS];
static struct worker_info prod_info[NUM_PRODUCERS];
static struct worker_info cons_info[NUM_CONSUMERS];

static pthread_mutex_t ui_lock = PTHREAD_MUTEX_INITIALIZER;
static char event_logs[LOG_LINES][128];
static int next_item_id = 1;

static void dummy_sig_handler(int sig) { (void)sig; }

static void add_log(const char *msg)
{
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    pthread_mutex_lock(&ui_lock);
    for (int i = LOG_LINES - 1; i > 0; i--)
        memcpy(event_logs[i], event_logs[i - 1], sizeof(event_logs[i]));
    snprintf(event_logs[0], sizeof(event_logs[0]), "%02d:%02d:%02d | %s",
             t->tm_hour, t->tm_min, t->tm_sec, msg);
    pthread_mutex_unlock(&ui_lock);
}

static void *producer_thread(void *arg)
{
    int id = *(int *)arg;
    char msg[96];

    while (keep_running) {
        if (!workers_active) {
            prod_info[id].state = STATE_PAUSED;
            usleep(50000);
            continue;
        }

        struct pc_item item;
        pthread_mutex_lock(&ui_lock);
        item.id = next_item_id++;
        pthread_mutex_unlock(&ui_lock);
        item.value = 10 + (rand() % 90);
        item.producer_id = id;

        prod_info[id].state = STATE_BLOCKED; /* Changes to RUNNING once write returns */
        ssize_t n = write(fd, &item, sizeof(item));
        if (n == sizeof(item)) {
            prod_info[id].state = STATE_RUNNING;
            prod_info[id].count++;
            prod_info[id].last_item_id = item.id;
            prod_info[id].last_value = item.value;
            snprintf(msg, sizeof(msg), "PROD #%d wrote Item#%d (val=%d)", id, item.id, item.value);
            add_log(msg);
        } else if (errno == EINTR && !keep_running) {
            break;
        }

        if (prod_delay_ms > 0)
            usleep(prod_delay_ms * 1000);
    }
    return NULL;
}

static void *consumer_thread(void *arg)
{
    int id = *(int *)arg;
    char msg[96];

    while (keep_running) {
        if (!workers_active) {
            cons_info[id].state = STATE_PAUSED;
            usleep(50000);
            continue;
        }

        struct pc_item item;
        cons_info[id].state = STATE_BLOCKED;
        ssize_t n = read(fd, &item, sizeof(item));
        if (n == sizeof(item)) {
            cons_info[id].state = STATE_RUNNING;
            cons_info[id].count++;
            cons_info[id].last_item_id = item.id;
            cons_info[id].last_value = item.value;
            snprintf(msg, sizeof(msg), "CONS #%d read  Item#%d (val=%d from P%d)",
                     id, item.id, item.value, item.producer_id);
            add_log(msg);
        } else if (errno == EINTR && !keep_running) {
            break;
        }

        if (cons_delay_ms > 0)
            usleep(cons_delay_ms * 1000);
    }
    return NULL;
}

static const char *state_str(worker_state_t s)
{
    if (s == STATE_RUNNING) return "RUNNING";
    if (s == STATE_BLOCKED) return "WAIT/IO";
    return "PAUSED ";
}

int main(void)
{
    struct sigaction sa = {0};
    sa.sa_handler = dummy_sig_handler;
    sigaction(SIGUSR1, &sa, NULL);

    fd = open("/dev/" DEVICE_NAME, O_RDWR);
    if (fd < 0) {
        perror("Failed to open /dev/pc_buffer (did you insmod pc_module.ko?)");
        return 1;
    }

    srand(time(NULL));
    int ids[NUM_PRODUCERS > NUM_CONSUMERS ? NUM_PRODUCERS : NUM_CONSUMERS];
    for (int i = 0; i < NUM_PRODUCERS; i++) {
        ids[i] = i;
        prod_info[i].id = i;
        pthread_create(&prod_tids[i], NULL, producer_thread, &ids[i]);
    }
    for (int i = 0; i < NUM_CONSUMERS; i++) {
        cons_info[i].id = i;
        pthread_create(&cons_tids[i], NULL, consumer_thread, &ids[i]);
    }

    initscr();
    cbreak();
    noecho();
    curs_set(0);
    nodelay(stdscr, TRUE);
    start_color();
    init_pair(1, COLOR_GREEN, COLOR_BLACK);
    init_pair(2, COLOR_RED, COLOR_BLACK);
    init_pair(3, COLOR_YELLOW, COLOR_BLACK);
    init_pair(4, COLOR_CYAN, COLOR_BLACK);

    add_log("System started with 4 Producers & 4 Consumers");

    while (keep_running) {
        struct pc_stats st;
        if (ioctl(fd, PC_IOC_GET_STATS, &st) < 0)
            break;

        erase();
        attron(COLOR_PAIR(4) | A_BOLD);
        mvprintw(0, 2, "KERNEL PRODUCER-CONSUMER MONITOR (/dev/%s)", DEVICE_NAME);
        attroff(COLOR_PAIR(4) | A_BOLD);
        mvprintw(1, 2, "Mode: %-45s | Workers: %s",
                 mode_name, workers_active ? "ACTIVE" : "PAUSED");

        /* Section 1: Circular Buffer Slots */
        mvprintw(3, 2, "[1] KERNEL CIRCULAR BUFFER (%d / %d occupied)  HEAD=%d  TAIL=%d",
                 st.count, st.capacity, st.head, st.tail);
        int row = 4, col = 2;
        for (int i = 0; i < st.capacity; i++) {
            int filled = 0;
            if (st.count == st.capacity) filled = 1;
            else if (st.count > 0) {
                if (st.head > st.tail) filled = (i >= st.tail && i < st.head);
                else filled = (i >= st.tail || i < st.head);
            }

            if (filled) attron(COLOR_PAIR(1) | A_BOLD);
            else        attron(COLOR_PAIR(3));

            char mark = ' ';
            if (i == st.head && i == st.tail) mark = '*';
            else if (i == st.head) mark = 'H';
            else if (i == st.tail) mark = 'T';

            if (filled)
                mvprintw(row, col, "[%02d%c:%3d]", i, mark, st.buffer[i].value);
            else
                mvprintw(row, col, "[%02d%c: --]", i, mark);

            attroff(COLOR_PAIR(1) | COLOR_PAIR(3) | A_BOLD);
            col += 10;
            if ((i + 1) % 8 == 0) { row++; col = 2; }
        }

        /* Section 2: 4 Producers & 4 Consumers */
        int wrow = row + 1;
        mvprintw(wrow, 2, "[2] WORKER THREADS (4 Producers vs 4 Consumers)");
        for (int i = 0; i < 4; i++) {
            mvprintw(wrow + 1 + i, 2,
                     "P%d [%s] Done:%5lu Last:#%-4d(%2d) | C%d [%s] Done:%5lu Last:#%-4d(%2d)",
                     i, state_str(prod_info[i].state), prod_info[i].count,
                     prod_info[i].last_item_id, prod_info[i].last_value,
                     i, state_str(cons_info[i].state), cons_info[i].count,
                     cons_info[i].last_item_id, cons_info[i].last_value);
        }

        /* Section 3: Kernel Sync & Integrity Metrics */
        int srow = wrow + 6;
        long diff = (long)st.total_produced - (long)st.total_consumed;
        int ok = (diff == st.count);
        mvprintw(srow, 2, "[3] KERNEL SYNC METRICS");
        mvprintw(srow + 1, 2, "Total Produced: %-8lu  Total Consumed: %-8lu  Integrity: ",
                 st.total_produced, st.total_consumed);
        attron(COLOR_PAIR(ok ? 1 : 2) | A_BOLD);
        printw("%s (%ld == %d)", ok ? "PASS" : "FAIL", diff, st.count);
        attroff(COLOR_PAIR(1) | COLOR_PAIR(2) | A_BOLD);

        mvprintw(srow + 2, 2, "Prod Blocked Count: %-6lu (Sleeping Now: %d)  |  Cons Blocked Count: %-6lu (Sleeping Now: %d)",
                 st.prod_waits, st.active_prod_waiters,
                 st.cons_waits, st.active_cons_waiters);

        /* Section 4: Event Log */
        int lrow = srow + 4;
        mvprintw(lrow, 2, "[4] LIVE EVENT LOG");
        pthread_mutex_lock(&ui_lock);
        for (int i = 0; i < LOG_LINES; i++)
            mvprintw(lrow + 1 + i, 4, "%-72s", event_logs[i]);
        pthread_mutex_unlock(&ui_lock);

        /* Section 5: Controls */
        int crow = lrow + LOG_LINES + 2;
        mvprintw(crow, 2, "[1]Balanced  [2]Full-Test(Prod Block)  [3]Empty-Test(Cons Block)  [4]Stress(0ms)");
        mvprintw(crow + 1, 2, "[Space]Pause/Resume  [p]Manual Produce  [c]Manual Consume  [r]Reset  [q]Quit");

        refresh();

        int ch = getch();
        if (ch == 'q' || ch == 'Q') {
            keep_running = 0;
        } else if (ch == '1') {
            prod_delay_ms = 500; cons_delay_ms = 500;
            mode_name = "BALANCED (4P @ 500ms, 4C @ 500ms)";
            add_log("Switched to Mode 1: Balanced");
        } else if (ch == '2') {
            prod_delay_ms = 80; cons_delay_ms = 900;
            mode_name = "BUFFER FULL TEST (Fast Prod 80ms / Slow Cons 900ms)";
            add_log("Switched to Mode 2: Buffer Full Test");
        } else if (ch == '3') {
            prod_delay_ms = 900; cons_delay_ms = 80;
            mode_name = "BUFFER EMPTY TEST (Slow Prod 900ms / Fast Cons 80ms)";
            add_log("Switched to Mode 3: Buffer Empty Test");
        } else if (ch == '4') {
            prod_delay_ms = 0; cons_delay_ms = 0;
            mode_name = "FULL-SPEED STRESS (0ms delay - race check)";
            add_log("Switched to Mode 4: 0ms Stress");
        } else if (ch == ' ') {
            workers_active = !workers_active;
            add_log(workers_active ? "Workers RESUMED" : "Workers PAUSED");
        } else if (ch == 'p') {
            struct pc_item item = { .id = next_item_id++, .value = 99, .producer_id = 9 };
            fcntl(fd, F_SETFL, 0);
            if (st.count < st.capacity && write(fd, &item, sizeof(item)) > 0)
                add_log("Manual Produce: Item added");
            else
                add_log("Manual Produce skipped (Buffer Full)");
        } else if (ch == 'c') {
            struct pc_item item;
            if (st.count > 0 && read(fd, &item, sizeof(item)) > 0)
                add_log("Manual Consume: Item removed");
            else
                add_log("Manual Consume skipped (Buffer Empty)");
        } else if (ch == 'r') {
            ioctl(fd, PC_IOC_RESET);
            add_log("Kernel buffer & counters RESET");
        }

        usleep(100000); /* 100ms refresh */
    }

    endwin();

    /* Wake any threads blocked inside kernel read/write so join never hangs */
    for (int i = 0; i < NUM_PRODUCERS; i++) pthread_kill(prod_tids[i], SIGUSR1);
    for (int i = 0; i < NUM_CONSUMERS; i++) pthread_kill(cons_tids[i], SIGUSR1);
    for (int i = 0; i < NUM_PRODUCERS; i++) pthread_join(prod_tids[i], NULL);
    for (int i = 0; i < NUM_CONSUMERS; i++) pthread_join(cons_tids[i], NULL);

    close(fd);
    return 0;
}
