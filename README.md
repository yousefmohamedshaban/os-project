# OS Project (FOS kernel)

Course project for the Operating Systems course, Faculty of Computer and Information Sciences, Ain Shams University. It is built on the FOS/JOS teaching kernel: a small 32-bit x86 operating system that boots under Bochs and gives you a `FOS>` console prompt.

## What is in here

| Path | Contents |
| --- | --- |
| `boot/` | Boot loader and the entry point that jumps into the kernel |
| `kern/` | Kernel: memory management (physical, virtual, page file, working set, kernel heap), process and environment handling, CPU scheduling (MLFQ), traps and system calls, IPC (private and public mailboxes), concurrency primitives, console and commands, kernel tests |
| `lib/` | User-level library linked into every user program: system call stubs, console I/O, strings, user heap, user-side IPC |
| `user/` | User programs and test programs (IPC tests, scheduling tests, memory tests, sorting/matrix benchmarks) |
| `inc/` | Shared headers: memory layout, mmu, trap frames, IPC, environment definitions |
| `GNUmakefile` | Top-level build: compiles everything into `obj/` and links the kernel image |
| `.bochsrc` | Bochs machine configuration (256 MB RAM, 8 CPUs, boots the built image as an ATA disk) |
| `.bochsrc-debug` | Bochs configuration with the GDB stub enabled |
| `.cproject`, `.project`, `.settings/` | Eclipse CDT project files |
| `coding` | Coding style used throughout the tree |

## Requirements

- A 32-bit x86 ELF cross toolchain: `i386-elf-gcc`, `i386-elf-as`, `i386-elf-ld`, `i386-elf-objcopy`, `i386-elf-objdump`, `i386-elf-nm` (the makefile also tries a host `gcc`/`objdump` that targets 32-bit x86 if no cross toolchain is installed).
- `perl` (used to merge makefile dependency files).
- Bochs to run the result.

## Build

```sh
make          # builds obj/kern/bochs.img
make clean    # removes obj/
```

The build product is a flat disk image at `obj/kern/bochs.img`, which `.bochsrc` attaches as `ata0-master`.

## Run

```sh
make bochs
```

or start Bochs yourself with the provided configuration:

```sh
bochs -q -f .bochsrc
```

On Windows, `bochscon.bat` opens a console in the project directory and starts Bochs with the project configuration, and `FOS_Developer_Console.bat` opens a console with the toolchain paths added.

`.bochsrc` points at two Bochs BIOS ROM images, `./BIOS-bochs-latest` and `./VGABIOS-lgpl-latest`. Those files are not committed here (they ship with Bochs); copy them next to `.bochsrc`, or point `romimage` and `vgaromimage` at your Bochs installation.

## Using the kernel

At the `FOS>` prompt the useful commands are:

- `help` - list all commands
- `run <program> <working_set>` - create and run one user program
- `load <program> <working_set>` then `runall` - load a program and run everything loaded
- `loadN <N> <program> <working_set>` then `runall` - load N copies and run them concurrently

User program names are the file names in `user/` without the `.c` extension, for example `run ipc1_0 200`.

## Notes

- `inc/mmu.h` sets `NCPUS`; keep it at 4 for multi-CPU runs and drop it to 1 for tests that require a single CPU (the CPU scheduling tests do).
- Kernel tests are run from the prompt (`tst_kheap`, `tst_dynamic_allocator`, `tst_scheduler`, `tst_working_set`, `tst_commands`, and the `ipc*` programs), and some of them need the kernel heap and page file set to interrupt-driven I/O in `kern/cons/console.h` and `inc/disk.h`.
