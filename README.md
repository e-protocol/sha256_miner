# ⚡ sha256_miner

![Version](https://shields.io)
![Language](https://shields.io)
![Platform](https://shields.io)
![Backend](https://shields.io)
![Protocol](https://shields.io)

A high-performance hybrid **SHA-256** miner written in C++ for **Debian x64**, featuring **OpenCL** GPU acceleration, CPU worker support, `midstate` pre-computation optimization, and full **Stratum v1** protocol support.

---

## 🚀 Key Features

* **SHA-256 Midstate Optimization:** Pre-computes the first chunk of the block header on the CPU, offloading only the `midstate` and `tail` (in Big-Endian) to the OpenCL kernel (`src/kernel.cl`).
* **Hybrid CPU & GPU Mining:** Supports running dedicated CPU worker threads (`cpu_miners`) alongside OpenCL GPU compute units.
* **Lock-Free / Low-Latency Task Pipeline:** Thread-safe queues (`AQueue`) and `SpinLock` synchronization for instant updates to `share_target` and `network_target`.
* **Fine-Grained Hardware Control:** Configurable OpenCL workgroup/thread count (`gpu_threads`), load percentage (`gpu_load`), vendor filtering (`vendors`), and hex `extranonce2` search ranges (`en2_start` / `en2_end`).
* **Direct Hardware Telemetry:** Reads GPU metrics directly via the Linux DRM sysfs interface (`/sys/class/drm/card0/device/`).
* **Connection Resilience:** Built-in `keep-alive` handling, automatic reconnection timeouts, and structured file logging in `/var/log/sha256_miner`.

---

## 🛠 Technical Specifications

| Parameter | Value |
| :--- | :--- |
| **Algorithm** | SHA-256 |
| **Compute Backend** | OpenCL (`src/kernel.cl`) + Multi-threaded CPU |
| **Protocol** | Stratum v1 |
| **Target OS** | Debian Linux (x86_64) |
| **GPU Batch Size** | `1024 * 1024` (1,048,576 hashes per batch) |
| **Configuration File** | `settings.json` |
| **Log Directory** | `/var/log/sha256_miner` |

---

## ⚙️ Configuration (`settings.json`)

Create a `settings.json` file in the build/working directory before running:

```json
{
    "cpu_miners": 1,
    "difficulty": 8,
    "en2_end": "FFFFFFFF",
    "en2_start": "0005a544",
    "gpu_load": 40,
    "gpu_threads": 256,
    "password": "x",
    "port": 3333,
    "server": "solo.ckpool.org",
    "vendors": [
        "AMD",
        "Advanced Micro Devices",
        "Mesa"
    ],
    "wallet": "YOUR_BTC_WALLET_ADDRESS"
}
```

### Parameter Reference

* `server` / `port` — Stratum pool hostname/IP and port (e.g., `solo.ckpool.org:3333`).
* `wallet` / `password` — Payout wallet address (with optional `.worker` suffix) and pool password.
* `difficulty` — Initial share difficulty (`share_target`).
* `cpu_miners` — Number of CPU mining threads.
* `gpu_threads` — Number of OpenCL GPU worker threads (default: `256`).
* `gpu_load` — Target GPU utilization percentage (`1–100`).
* `vendors` — List of OpenCL platform/device vendor strings to match (e.g., `"AMD"`, `"Advanced Micro Devices"`, `"Mesa"`).
* `en2_start` / `en2_end` — 4-byte `extranonce2` search range in hex (`00000000`–`FFFFFFFF`) for partitioning work across multiple instances.

---

## 📦 Build & Run (Debian x64)

### Prerequisites
Install CMake, a C++ compiler, and OpenCL headers/ICD loader:
```bash
sudo apt update
sudo apt install -y build-essential cmake opencl-headers ocl-icd-opencl-dev
```

### Build
```bash
git clone https://github.com
cd sha256_miner

mkdir build && cd build
cmake ..
make -j\$(nproc)
```

### Run
```bash
# Prepare the log directory
sudo mkdir -p /var/log/sha256_miner
sudo chmod 777 /var/log/sha256_miner

# Place your configured settings.json in the build directory and start mining
./sha256_miner
```

---

## 🔒 Security Note (`.gitignore`)

Keep `settings.json` and the `build/` directory in `.gitignore` so your personal wallet address and local build artifacts are never pushed to GitHub:

```gitignore
build/
settings.json
*.o
sha256_miner
```

---

## ⚠️ Disclaimer

This software is provided "as is" for educational and research purposes. The author is not responsible for any hardware damage or overheating caused by sustained high-load operation.
