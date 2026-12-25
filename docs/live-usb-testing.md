# Windows Live USB Testing Guide (A-05 Wave 2)

This guide explains how Windows users with **NVIDIA Turing (GTX 16 / RTX 20)**, **Ada Lovelace (RTX 40)**, or **Blackwell (RTX 50)** GPUs can run the automated `glx-vk-present` compatibility suite and contribute a verified **A-05 Wave 2** report using a RAM-only Linux Live USB—without installing Linux or touching your Windows partitions.

---

## Why a Live USB?

`glx-vk-present` is a Linux `LD_PRELOAD` shim that intercepts GLX/XWayland presentation and performs zero-host-copy POSIX file-descriptor interop (`GL_EXT_memory_object_fd`, `GL_EXT_semaphore_fd`, `VK_KHR_external_memory_fd`, `VK_KHR_external_semaphore_fd`) into Vulkan Xlib WSI (`VK_KHR_xlib_surface`).

- **Native Windows:** Does not use GLX, XWayland, or POSIX opaque-FD external memory/semaphore handles.
- **WSL2 / WSLg:** Routes OpenGL/Vulkan through Mesa `d3d12` translation rather than the native Linux NVIDIA kernel/userspace driver stack.
- **Standard VMs (VirtualBox, VMware, Hyper-V):** Expose virtualized GPUs without native NVIDIA Linux driver + WSI passthrough.
- **Live USB (RAM-only):** Boots a real Linux kernel and native NVIDIA Wayland/XWayland driver stack entirely in RAM, leaving your Windows drive and partitions completely untouched.

---

## Prerequisites & Safety Warning

- **GPU (A-05 Wave 2 targets):** NVIDIA Turing (GTX 16 / RTX 20), Ada Lovelace (RTX 40), or Blackwell (RTX 50) — single-GPU desktop (`native`) or hybrid laptop (`NVIDIA PRIME`).
- **Hardware:** `8 GB+` USB flash drive, `8–16 GB+` system RAM, and an active internet connection (Ethernet or Wi-Fi).

> **WARNING — Secure Boot & BitLocker (Windows 11):**
> Most Windows 11 PCs ship with **Secure Boot** enabled by default. Booting unsigned Arch-based Live ISOs (such as CachyOS or EndeavourOS) may require temporarily disabling Secure Boot in UEFI/BIOS.
> - If **BitLocker** device encryption is enabled on your Windows drive, **back up your BitLocker recovery key BEFORE changing any Secure Boot or UEFI setting** (otherwise Windows may prompt for the recovery key on next boot).
> - After finishing the test and unplugging the USB drive, **re-enable Secure Boot** before booting back into Windows.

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
3. In the Live ISO boot menu, choose the **NVIDIA** boot entry (never `nouveau` / open-source fallback).
4. Once the desktop loads, connect to Wi-Fi or Ethernet, and **close the welcome/installer window without clicking Install**.

---

## Step 3 — Verify Driver and Wayland + XWayland

Open a terminal (e.g., **Konsole**) and run:

```bash
nvidia-smi --query-gpu=name,driver_version --format=csv,noheader
echo "SESSION=$XDG_SESSION_TYPE DESKTOP=$XDG_CURRENT_DESKTOP DISPLAY=$DISPLAY"
```

Confirm all three checks before proceeding:
- `nvidia-smi` prints your exact **NVIDIA GPU model** and **driver version** (no errors).
- `SESSION=wayland`.
- `DISPLAY` is non-empty (e.g., `:0` or `:1`, confirming XWayland is active).

---

## Step 4 — Install Build Tools in RAM & Run the Collector

Run the following single command block (everything installs and builds in RAM under `/tmp`, leaving your Windows disk untouched):

```bash
sudo pacman -Sy --needed --noconfirm gcc make pkgconf git vulkan-headers vulkan-validation-layers libglvnd libx11 lsof

git clone https://github.com/Darkitsuki/glx-vk-present.git /tmp/glx-vk-present
cd /tmp/glx-vk-present
make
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
5. Shut down the Live session cleanly, unplug the USB flash drive, **re-enable Secure Boot** in UEFI/BIOS if you disabled it, and boot back into Windows.
