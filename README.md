# Kernel-Based Producer-Consumer System

A Linux character device driver (`pc_module.ko`) implementing a thread-safe bounded circular buffer in kernel space, paired with a multi-threaded `ncurses` terminal monitor (`pc_tui`) and a CLI throughput benchmark (`pc_stress`).

## Architecture

- **Kernel Module (`kernel/pc_module.c`)**:
  - Exposes `/dev/pc_buffer` for `read()`, `write()`, and `ioctl()` (`PC_IOC_GET_STATS`, `PC_IOC_RESET`).
  - Exposes `/proc/pc_status` for read-only kernel-side metrics.
  - Uses `mutex` for mutual exclusion and `wait_queue_head_t` (`prod_queue`, `cons_queue`) to block producers when full and consumers when empty.
- **Terminal UI (`user/pc_tui.c`)**:
  - Spawns 4 Producer threads, 4 Consumer threads, and 1 UI thread refreshing at 10 FPS.
  - Displays live circular buffer slots, `HEAD`/`TAIL` pointers, thread states, wait counts, integrity checks, and an event log.
- **CLI Benchmark (`user/pc_stress.c`)**:
  - Measures throughput (items/sec) and wait counts for configurable producer/consumer counts and item volumes.

## Project Structure

```text
Kernel_based_producer_consumer/
├── common/
│   └── pc_common.h        # Shared structs, device/proc names, and ioctl definitions
├── kernel/
│   ├── Makefile           # Kernel module build configuration
│   └── pc_module.c        # Linux character device driver
├── user/
│   ├── Makefile           # User-space build configuration
│   ├── pc_tui.c           # ncurses live dashboard
│   └── pc_stress.c        # CLI stress-test benchmark
├── BUILD_GUIDE.md         # Detailed build instructions (Ubuntu/Debian & WSL2)
└── README.md
```

## Build and Run

For detailed prerequisites (including WSL2 kernel setup), see [BUILD_GUIDE.md](BUILD_GUIDE.md).

```bash
# 1. Build kernel module and user-space programs
cd kernel && make
cd ../user && make

# 2. Load the kernel module (buffer capacity: 16)
sudo insmod ../kernel/pc_module.ko buf_size=16
sudo chmod 666 /dev/pc_buffer

# 3. Run the Terminal UI or CLI benchmark
./pc_tui
./pc_stress 4 4 10000

# 4. Inspect /proc status and unload
cat /proc/pc_status
sudo rmmod pc_module
```

## Controls (`pc_tui`)

| Key | Action |
| --- | --- |
| `1` | Balanced mode (4P @ 500ms, 4C @ 500ms) |
| `2` | Buffer Full test (Fast Producers, Slow Consumers) |
| `3` | Buffer Empty test (Slow Producers, Fast Consumers) |
| `4` | High-speed stress mode (0ms delay) |
| `Space` | Pause / Resume worker threads |
| `p` | Manual produce (1 item, `producer_id = 9`) |
| `c` | Manual consume (1 item) |
| `r` | Reset kernel buffer and counters |
| `q` | Quit |

## Screenshots

### Initial Interface
![Initial Interface](Initial_Interface.png)

### Balanced Mode
![Balanced Mode](Balanced_mode.png)

### Manual Produce
![Manual Produce](Manual_produce.png)

### Manual Consume
![Manual Consume](Manual_consume.png)

### Reset
![Reset](Reset.png)

### Quit
![Quit](Quit.png)

## License

This project is licensed under the MIT License.
See the [LICENSE](LICENSE) file for details.


## Contact

*   **GitHub:** [manolina-13](https://github.com/manolina-13)
*   **Email:** manolinadas2004@gmail.com
