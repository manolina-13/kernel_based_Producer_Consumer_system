# Kernel-Based Producer-Consumer System — Build & Execution Guide

## 1. Project Structure

```text
Kernel_based_producer_consumer/
├── common/
│   └── pc_common.h        # Shared structs, device/proc names, and ioctl definitions
├── kernel/
│   ├── Makefile           # Kernel module build configuration
│   └── pc_module.c        # Linux character device driver (/dev/pc_buffer, /proc/pc_status)
├── user/
│   ├── Makefile           # User-space build configuration
│   ├── pc_tui.c           # ncurses live dashboard (4 Producers + 4 Consumers + UI)
│   └── pc_stress.c        # CLI stress-test & throughput benchmark tool
└── BUILD_GUIDE.md         # This document
```

---

## 2. Prerequisites

### Option A: Standard Ubuntu / Debian (Native or VM)
```bash
sudo apt update
sudo apt install -y build-essential linux-headers-$(uname -r) libncurses-dev
```

### Option B: Windows WSL2 (Ubuntu)
WSL2 does not include `linux-headers-$(uname -r)` via `apt`, so you must build Microsoft's WSL2 kernel once and boot WSL2 with it:

1. **Install build dependencies** inside Ubuntu (WSL2):
   ```bash
   sudo apt update
   sudo apt install -y build-essential libncurses-dev bc bison flex libssl-dev libelf-dev
   ```
2. **Clone and build the WSL2 kernel** matching `uname -r` (e.g., `6.18.58.1-microsoft-standard-WSL2`):
   ```bash
   cd ~
   git clone --depth 1 --branch linux-msft-wsl-6.18.58.1 https://github.com/microsoft/WSL2-Linux-Kernel.git
   cd WSL2-Linux-Kernel
   zcat /proc/config.gz > .config
   make olddefconfig
   make -j4
   ```
3. **Boot WSL2 with your built kernel** (so `struct module` and `vermagic` match `pc_module.ko`):
   - In Ubuntu (WSL2):
     ```bash
     mkdir -p /mnt/c/Users/manol/wsl2-kernel
     cp ~/WSL2-Linux-Kernel/arch/x86/boot/bzImage /mnt/c/Users/manol/wsl2-kernel/bzImage
     ```
   - In **Windows PowerShell**:
     ```powershell
     @"
     [wsl2]
     kernel=C:\\Users\\manol\\wsl2-kernel\\bzImage
     "@ | Set-Content -Encoding ASCII "$env:USERPROFILE\.wslconfig"
     wsl --shutdown
     ```
   - Reopen Ubuntu (WSL2).

---

## 3. Build Steps

### Step 1: Compile the Kernel Module
- **On Standard Ubuntu / Debian:**
  ```bash
  cd kernel
  make
  ```
- **On WSL2:**
  ```bash
  cd /mnt/c/Users/manol/Desktop/Kernel_based_producer_consumer/kernel
  make KDIR=~/WSL2-Linux-Kernel
  ```
This produces `pc_module.ko` in `kernel/`.

### Step 2: Compile the User-Space Programs
```bash
cd ../user
make
```
This produces two binaries in `user/`:
- `pc_tui` — Interactive `ncurses` Terminal UI
- `pc_stress` — CLI benchmark tool

---

## 4. Load the Kernel Module

Load `pc_module.ko` with a circular buffer capacity (1 to 32, default 16):

```bash
sudo insmod ../kernel/pc_module.ko buf_size=16
sudo chmod 666 /dev/pc_buffer
dmesg | tail -n 5
```

You should see a kernel log message confirming `/dev/pc_buffer` was loaded with capacity `16`.

---

## 5. Run & Test the System

### A. Interactive Terminal UI (`pc_tui`)
From the `user/` directory:

```bash
./pc_tui
```

**Interactive Controls:**
- `[1]` **Balanced**: 4 Producers @ 500ms, 4 Consumers @ 500ms
- `[2]` **Buffer Full Test**: Fast Producers (80ms) / Slow Consumers (900ms) — demonstrates Producer blocking
- `[3]` **Buffer Empty Test**: Slow Producers (900ms) / Fast Consumers (80ms) — demonstrates Consumer blocking
- `[4]` **Full-Speed Stress**: 0ms delay — verifies zero race conditions
- `[Space]` **Pause / Resume** all worker threads
- `[p]` **Manual Produce** a single item
- `[c]` **Manual Consume** a single item
- `[r]` **Reset** kernel buffer and counters
- `[q]` **Quit** cleanly

### B. Inspect `/proc/pc_status`
In another terminal, view live kernel-side counters:

```bash
cat /proc/pc_status
```

### C. Run CLI Benchmark (`pc_stress`)
Syntax: `./pc_stress <num_producers> <num_consumers> <items_per_producer>`

Example (4 Producers, 4 Consumers, 10,000 items each = 40,000 total items):

```bash
./pc_stress 4 4 10000
```

---

## 6. Clean Up & Unload

Unload the kernel module when finished:

```bash
sudo rmmod pc_module
dmesg | tail -n 5
```

To clean build artifacts:

```bash
cd kernel && make clean
cd ../user && make clean
```
