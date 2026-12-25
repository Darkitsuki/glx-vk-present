# Windows Live USB Testing Guide (A-05 Wave 2)

This guide explains how Windows users with **NVIDIA Turing (GTX 16 / RTX 20)**, **Ada Lovelace (RTX 40)**, or **Blackwell (RTX 50)** GPUs can run the automated `glx-vk-present` compatibility suite and contribute a verified **A-05 Wave 2** report using a Linux Live USB—without installing Linux or modifying your Windows installation.

---

## Why a Live USB?

`glx-vk-present` is a Linux `LD_PRELOAD` shim that intercepts GLX/XWayland presentation and performs zero-host-copy POSIX file-descriptor interop (`GL_EXT_memory_object_fd`, `GL_EXT_semaphore_fd`, `VK_KHR_external_memory_fd`, `VK_KHR_external_semaphore_fd`) into Vulkan Xlib WSI (`VK_KHR_xlib_surface`).

- **Native Windows:** Does not use GLX, XWayland, or POSIX opaque-FD external memory/semaphore handles.
- **WSL2 / WSLg:** Routes OpenGL/Vulkan through Mesa `d3d12` translation rather than the native Linux NVIDIA kernel/userspace driver stack.
- **Standard VMs (VirtualBox, VMware, Hyper-V):** Expose virtualized GPUs without native NVIDIA Linux driver + WSI passthrough. *(A KVM/VFIO virtual machine with direct **PCIe GPU passthrough** is a valid technical exception, though outside the scope of this quick Live USB guide.)*
- **Live USB:** The Live session runs without installing Linux or requiring changes to your Windows partitions. A Live ISO typically uses a read-only root filesystem on USB with a writable overlay in RAM, so all test builds and temporary package changes stay in the Live environment. Do not open, mount, format, or modify your internal Windows partitions during testing.

---

## Prerequisites & Safety Warning

- **GPU (A-05 Wave 2 targets):** NVIDIA Turing (GTX 16 / RTX 20), Ada Lovelace (RTX 40), or Blackwell (RTX 50) — single-GPU desktop (`native`) or hybrid laptop (`NVIDIA PRIME`).
- **Hardware:** `8 GB+` USB flash drive, `8–16 GB+` system RAM, and an active internet connection (Ethernet or Wi-Fi).

> **WARNING — Secure Boot & BitLocker:**
> Many Windows PCs have Secure Boot enabled by default; check your device before proceeding. Booting unsigned Arch-based Live ISOs (such as CachyOS or EndeavourOS) may require temporarily disabling Secure Boot in UEFI/BIOS.
> 1. If **BitLocker** device encryption is enabled, confirm you have your 48-digit BitLocker recovery key backed up and **accessible from another device** (e.g., phone or printed copy) before changing any UEFI setting. See [Find your BitLocker recovery key (Microsoft Support)](https://support.microsoft.com/en-us/windows/security/encryption/find-your-bitlocker-recovery-key) and [BitLocker recovery overview (Microsoft Learn)](https://learn.microsoft.com/en-us/windows/security/operating-system-security/data-protection/bitlocker/recovery-overview).
> 2. Re-enabling Secure Boot afterward does **not** guarantee Windows will skip the BitLocker recovery screen.
> 3. If you are unfamiliar with UEFI/Secure Boot settings or unsure about the risks, do not proceed with toggling Secure Boot.

---

## Step 1 — Flash the Live USB on Windows

Download one of these Arch-based Live ISOs (both boot directly into a Wayland desktop with native NVIDIA drivers):

- **CachyOS Desktop ISO *(recommended, especially for RTX 50 Blackwell)*:** Ships KDE Plasma Wayland with recent `nvidia-open` kernel modules out-of-the-box.
- **EndeavourOS ISO:** Ships KDE Plasma Wayland with an NVIDIA boot option out-of-the-box.

Flash the ISO to your USB drive on Windows using **Rufus** or **Ventoy**.

---

## Step 2 — Boot into the Live NVIDIA Wayland Session

1. Reboot your PC and open the UEFI/BIOS boot menu (commonly `F12`, `F11`, `F8`, or `Esc` depending on motherboard/laptop).
2. Select your USB drive.
3. Choose the matching boot entry for your ISO:

| Live ISO | Boot Menu Entry | Notes |
| :--- | :--- | :--- |
| **CachyOS** | **Default boot entry** | Since the May 2025 release, CachyOS auto-detects the GPU and loads the matching NVIDIA kernel module automatically (no separate NVIDIA menu entry required). |
| **EndeavourOS** | **NVIDIA boot option** | Since Ganymede Neo (Jan 2026), this option uses `nvidia-open`, supporting Turing and newer GPUs (avoid `nouveau`). |

4. Once the desktop loads, connect to Wi-Fi or Ethernet, and **close the welcome/installer window without clicking Install**.

---

## Step 3 — Verify Driver, Wayland + XWayland, and Mounted Partitions

Open a terminal (e.g., **Konsole**) and run:

```bash
nvidia-smi --query-gpu=name,driver_version --format=csv,noheader
echo "SESSION=$XDG_SESSION_TYPE DESKTOP=$XDG_CURRENT_DESKTOP DISPLAY=$DISPLAY"
lsblk -o NAME,SIZE,FSTYPE,MOUNTPOINTS
```

Confirm all four checks before proceeding:
- `nvidia-smi` (the authoritative runtime driver check) prints your exact **NVIDIA GPU model** and **driver version** with no errors.
- `SESSION=wayland`.
- `DISPLAY` is non-empty (e.g., `:0` or `:1`, confirming XWayland is active).
- `lsblk` shows **no internal Windows partitions** (`ntfs` / Windows OS volumes) mounted.

---

## Step 4 — Install Build Tools in the Live Overlay & Run the Collector

First check whether the required build and validation packages (`gcc`, `make`, `pkgconf`, `git`, `vulkan-headers`, `vulkan-validation-layers`, `libglvnd`, `libx11`, `lsof`) are already available, or install any missing packages in the Live overlay when the ISO already has a synced package database:

```bash
sudo pacman -S --needed --noconfirm gcc make pkgconf git vulkan-headers vulkan-validation-layers libglvnd libx11 lsof
```

- **If the Live ISO has no populated sync database or requires refreshing package metadata:** Boot the latest ISO and run a full synced update (`sudo pacman -Syu --needed --noconfirm gcc make pkgconf git vulkan-headers vulkan-validation-layers libglvnd libx11 lsof`) when sufficient RAM is available for the Live overlay.
- **ArchWiki partial-upgrade warning:** Never run `pacman -Sy <pkg>` (partial upgrade) on an installed Arch Linux system, as updating the sync database without upgrading the system can break shared-library dependencies.

Once the build tools are ready, clone into `/tmp`, build with the unified `-Werror` flags, and run the collector:

```bash
git clone https://github.com/Darkitsuki/glx-vk-present.git /tmp/glx-vk-present
cd /tmp/glx-vk-present
make clean all CFLAGS="-Wall -Wextra -Werror -O2"
./scripts/compat-check.sh --with-syncval --output /tmp/report.md
```

- **Keep test windows visible:** The collector runs for ~1–2 minutes and briefly opens synthetic OpenGL/Vulkan test windows. Keep them visible on the active workspace (do **not** minimize, switch workspaces, or lock the screen), otherwise Wayland compositors throttle `fifo` benchmark frame callbacks.

---

## Step 5 — Submit Report & Return to Windows

1. Inspect `/tmp/report.md` in the terminal (`cat /tmp/report.md`) to review your 12-metric results. Hostname and email are never collected, and home-directory paths and GPU UUIDs are automatically redacted.
2. Open the GitHub Compatibility Report Issue Form in the Live USB browser (or copy `/tmp/report.md` to another device):
   - **[Submit a Compatibility Report](https://github.com/Darkitsuki/glx-vk-present/issues/new?template=compatibility-report.yml)**
3. Fill in the form fields, paste `/tmp/report.md`, and note `Live USB ISO` (along with the ISO name/version, e.g., CachyOS or EndeavourOS) in the Notes.
4. Report any `FAIL` or `PARTIAL` outcomes transparently without omitting failed attempts—those results are just as valuable for `v0.2.0` hardening.
5. Shut down the Live session cleanly, unplug the USB flash drive, **re-enable Secure Boot** in UEFI/BIOS if you disabled it (keeping your BitLocker recovery key handy), and boot back into Windows.
