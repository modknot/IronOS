# IronOS scheduler

A user program is a normal `struct task` on the ready queue. It carries
`TASK_FLAG_USER`, its own `cr3`, user entry, user stack, kernel stack top and
release callback. `task_start()` sets `TSS.rsp0` and calls
`user_enter_task(cr3, entry, user_stack)`, which loads the user table and
returns through an `iretq` frame. `schedule()` switches `CR3` on every user
task switch.

Tasks come from `task_pool[8]`; each has a 4 KiB `task_io_buf` for `SYS_WRITE`.
`SYS_EXIT` marks the task `TASK_DEAD` and calls `schedule()`; `task_reap()` at
the top of the next `schedule()` releases the address space, image pages and
the static task slot. `SYS_SLEEP` stores `sleep_until` in jiffies;
`wake_sleepers()` requeues the task from the PIT handler. HZ is 1000, so
milliseconds and ticks are the same number.

Task kernel stacks come from `task_stack_pool[8][65536]` in BSS. User page
tables identity-map the first 1 GiB and map one code page plus one stack page
at `0x0000008000000000`. They do not map the framebuffer.

## Job control and signals

`task_signal(pid, sig)` finds a live task, sets `TASK_FLAG_SIGNALED` and
`exit_code = 128 + sig`, and for a sleeping task clears `sleep_until` and
requeues it immediately. If the target is current, `need_resched` is set.
`schedule()` marks a signaled task dead instead of switching back to it, and
the syscall return path checks `TASK_FLAG_SIGNALED` so an interrupted
`CONSOLE_READ` or pipe wait returns to user mode only long enough to exit with
code 130 for signal 2.

`user_exec_waited()` sets `TASK_FLAG_WAITABLE` and the parent pid; the shell
stores the new pid in `shell_fg_pid`, routes input bytes to
`shell_fg_input` one newline-terminated line at a time, and polls
`task_try_wait_child()` from the shell loop. That helper takes a dead child's
exit code from the task list or reports 0 while the child is still alive;
the shell then prints `run: <name> exited with code <n>` and restores its
prompt. Ctrl+C calls `shell_interrupt_foreground()`, which prints `^C` and
signals the foreground pid with 2. `run <program> &` skips the wait and prints
the new pid instead.

Pipe I/O blocks by sleeping in a short retry loop (`task_sleep_ms(2)` in the
reader/writer path), checks `TASK_FLAG_SIGNALED` on every pass, and returns
EOF when the writer count reaches zero or `-EPIPE` when the reader count does.

## Verified

2026-12-05, UEFI QEMU, normal GUI boot path, serial console:

```
ironos:/ # user 8
user: spawned pid 1 (204 byte image)
...
user: spawned pid 8 (204 byte image)
ps
  0 running 3 main
  1 sleep 9 user
  ...
  8 sleep 9 user
... eight Exiting lines
ps
  0 running 3 main
ironos:/ # user 2
user: spawned pid 9 (204 byte image)
user: spawned pid 10 (204 byte image)
ps
  0 running 5 main
  9 sleep 10 user
  10 sleep 9 user
... two Exiting lines
ps
  0 running 1 main
```

Eight user tasks ran concurrently, `ps` listed all eight with distinct pids,
and all eight were gone after exit. A second batch of two reused the released
slots as pid 9 and pid 10. The final `ps` contained only main.

The clean build boots to the desktop without a terminal. A temporary test
build calling `gui_launch_app(0)` produced `IronOS-process-live.png` (pid 1
and 2 sleeping) and `IronOS-process-after.png` (only main after both exited);
the delivery image does not contain that call. `IronOS-process-desktop.png`
is the default clean desktop.

All runs are QEMU UEFI. Real hardware is not tested for this build. Opening
the terminal by mouse click was not re-verified in this build; serial and PS/2
keyboard input were.

## Pitfalls found while bringing it up

**PE ImageSize excludes BSS.** `li->ImageSize` ends before `task_stack_pool`,
`task_pool` and the TSS. UEFI now sets
`kernel_image_end = ImageBase + ImageSize + 8 MiB` before `rust_mm_init()`.

**CR3 on every user switch.** `schedule()` must load `next->cr3` for a user
task and `kernel_cr3_save` for a kernel task; a stale CR3 faults at
`0x8000000000` after a timer preemption or sleep wake.

**Framebuffer writes from user CR3.** The user table does not map the GOP
framebuffer. `SYS_WRITE` copies the user buffer into the current task's
`io_buf`, switches to `kernel_cr3_save`, calls `printk()`, then restores the
user CR3.

**PIT EOI before schedule.** IRQ0 sends EOI before the handler because
`timer_interrupt()` may switch away and never return.

**IF after `switch_to`.** A new kernel task enters with interrupts disabled.
`task_start()` calls `sti()` before `t->fn()`; user tasks get IF from the
`iretq` frame.

**Static stack must not go back to the page allocator.**
`free_pages(t->stack_base, 8)` handed live BSS stack pages to user page tables
or task objects. `task_reap()` now only clears `task_slot_used[slot]`.

**Static task objects and per-task buffers.** `kzalloc(sizeof(*t))` shared the
page allocator with user tables. `task_pool[8]` now holds the objects and
`task_io_buf[8][4096]` holds the syscall bounce buffer. The old global `kbuf`
was overwritten when a printing user task was preempted.

**VMM destroy freed leaf pages.** `rust_vmm_destroy()` used to free every
present 4 KiB leaf in addition to the page tables; `user_task_release()` then
freed the same code and stack pages again. Destroy now frees only the
PML4/PDPT/PD/PT pages. `user_spawn()` refuses a code or stack page already
owned by a live task.

**One earlier user fault.** Before the ownership fixes, one stress run
faulted at user `rip=0x800000001e`, `cr2=0x3`, `error=0x7`, with valid
`TSS.rsp0`; the user code page had been zeroed under the running task. The
same eight-plus-two workload has not reproduced it after the leaf-page and
duplicate-page fixes, but the sample is QEMU-only.

**Scaled blit source.** `gfx_blit_scaled()` checks `src`, `sw`/`sh` and every
row pointer against 4 GiB. `wallpaper_init()` resets its pointers before
rebuilding.

**Framebuffer present.** A 1280x800 `memcpy()` to the GOP framebuffer stalled;
the row loop writes pixels one at a time.

## Recovery pointer

```
cd <repo>
mingw32-make ZIG=<path-to-zig.exe> uefi
```

QEMU UEFI:

```
qemu-system-x86_64 -machine q35 -m 256M ^
  -drive if=pflash,format=raw,readonly=on,file=<path-to-edk2-x86_64-code.fd> ^
  -drive file=fat:rw:build/uefi/esp,format=raw ^
  -device VGA,id=vga0 -display none ^
  -serial tcp:127.0.0.1:5555,server=on,wait=on -no-reboot
```

## SMP

On a multi-CPU machine `smp_start_aps()` copies a 16/32/64-bit trampoline to
physical `0x8000`, fills a parameter page at `0x6000`, sends INIT then two
SIPIs to every AP, and waits for each AP to mark itself online. The trampoline
receives the BSP's CR0, CR4 and EFER values so SSE instructions and NX page
walks work before the AP enters C code. Each AP loads the kernel GDT and IDT,
enables its local APIC, sets GS base to its own `sched_percpu[]` entry and
enters the idle loop. User tasks remain tied to CPU 0; kernel threads may be
taken from another CPU's ready queue by an idle AP.

The scheduler uses a global spinlock for task lists and one ready queue per
CPU. APs receive a reschedule IPI when a task is placed on their queue; a TLB
shootdown IPI reloads CR3 on each online AP and waits for an acknowledgement.
The BSP timer stays on the legacy LAPIC timer vector; each AP runs a one-shot
LAPIC timer on vector `0x45`. `isr_common` uses `swapgs` only when the saved
CS is ring 3, so kernel-mode AP interrupt paths keep the per-CPU GS pointer.

Verified in QEMU `-smp 2`: AP online, TLB shootdown `1/1`, a kernel worker ran
on CPU 1 (`per-cpu runqueue ok, worker cpu 1`), and userspace booted. Real
multi-core hardware and concurrent block/network I/O on APs are untested.
