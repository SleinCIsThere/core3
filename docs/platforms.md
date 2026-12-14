# OxC3 platforms (id: 0x1C32)

OxC3 platforms is what differs per operating system: the program's entry point, memory, files, the environment,
windows, input, monitors, dynamic libraries, child processes and network sockets. Everything above it (formats,
graphics, the tools) is written once against this layer.

This page is a map, not a reference: the API is the headers under `include/platforms/` (C++ wrappers in `file.hpp`,
`window.hpp` and `platform.hpp`). Which of these each platform supports is kept in one place, the
[Platforms table in STATUS.md](../STATUS.md#platforms).

## The platform

An application's entry point is `Platform_defineEntrypoint()`, which is `main` on most platforms and `android_main`
on Android, with `Platform_argc`, `Platform_argv` and `Platform_getData()` standing in for what each platform hands
it. The application calls `Platform_create` first, which also refuses a CPU without the SIMD level OxC3 was built
for, returns through `Platform_return` (Android has no exit code to return) and calls `Platform_cleanup` last. An
application whose entry point belongs to someone else (a Java or C# host) calls `Platform_create` the same way.

What the platform provides from then on:

- **The allocator.** Every allocation goes through it and is tracked, so the leaks left at exit are reported, in a
  debug build with where they were allocated. A custom allocator reports its own allocations to the same tracking.
- **The types.** The `RefPtrType`s of memory and encryption streams, file handles and file streams
  (`Platform_instance->types`), made from its allocator and kept until `Platform_cleanup`. A file call given NULL
  for a type uses the platform's; `File_read`'s output then comes from the platform's allocator.
- **The machine.** CPU vendor, features and topology (physical and logical cores, hybrid core counts, caches),
  installed and available memory, and what can still be committed where the system limits commit (Windows).
- **The environment.** Variables read as UTF-8 on every platform, Windows included, with typed readers that refuse
  a malformed value rather than reading it as a default. The C++ layer (`oxc::env`) reads any integer or float
  width with its range checked, comma separated lists, and a settings form that logs a malformed value by name. An empty variable is unset everywhere, since Windows cannot
  hold one. OxC3 reads the environment and never writes it.
- **The command line**, and the working and application directories.

## Files

Paths are OxC3's own, forward slashes on every platform, and resolve under one root: the working directory or the
application directory, chosen at `Platform_create`. A path escaping that root is refused, which is what makes it
safe to open a path that came out of a file.

There are two file systems behind one API:

- **Physical**: the files under that root. Not every platform has a writable one (web is read only).
- **Virtual**: files embedded in the executable (or the apk), under `//library/section/...`. The build packs a
  folder into an oiCA per section and links it in; the application loads a section when it needs it, which
  decrypts it into memory, and unloads it when it does not. Virtual files are read only. Libraries and sections
  let a large application load only what one part of it uses, and a library can depend on another's sections.

`File_openStream` on a `//` path returns a read only, seekable stream over the entry. The section can't be
unloaded while a stream is open.

The library names `access`, `function` and `network` are reserved: for files the user picks outside the root, for
file systems an application mounts itself, and for network paths.

Every call that opens a file takes a timeout: how long a failed open is retried before it fails. It defaults to 0
everywhere, `FileHandle::open` and `FileStream::open` included, so a missing file fails at once. Pass a timeout only
to wait out another process holding the file; `U64_MAX` retries a file that never appears forever. Between tries it
sleeps a quarter of the timeout plus a nanosecond, at most a second (`File_retryPause`).

An open file stream exposes its identity with `FileStream_identity`: bytes, device and file index of the open
regular file, modified and changed times in nanoseconds since the Unix epoch, and `strongChange`, true only on
filesystems that track changes finely on the open object (the ext family with non-zero fractional ctime, XFS, Btrfs,
tmpfs, APFS; local NTFS/ReFS on Windows). The ext family reports false when the fractional ctime is zero,
which its older inode formats leave inconclusive. The identity follows the open file, not the path: later
replacements of the path do not change it. Windows reports `strongChange` false when the API cannot back a strong
identity: a missing change time (FAT and exFAT; changed then stays 0), or a 128-bit file ID whose high half is
nonzero, because the low 64 bits alone can alias another file (the low half stays in `file`; a refused
FileIdInfo falls back to the 64-bit file index). A platform failure returns the platform's own error.

Durability is explicit: writes reach the file, but the operating system decides when they reach the storage.
`FileHandleRef_flush` syncs everything written through an open handle, `File_flush` syncs a path, and a folder
flush syncs the folder's own entries. A create or a rename is durable only once the parent folder is flushed too.
Syncing needs write access: flushing a handle opened without it is a no-op that reports success; on Windows a
path-specified flush fails while an open handle holds the file, or when the path is read-only.

In CMake, a section is added with `add_virtual_files(TARGET t NAME section ROOT folder SELF dir)`, a dependency on
another target's sections with `add_virtual_dependencies`, and both are applied by `apply_dependencies`.
Dependencies may not overlap: two dependencies that both include a third cannot be combined.

## Windows and monitors

A `WindowManager` owns windows and is bound to the thread that created it; everything about a window happens on
that thread. There are two kinds of window:

- **Physical**: a native window the platform shows, which receives input and knows the monitors it is on.
- **Virtual**: a render target with no display behind it, for headless rendering, tests and servers. It behaves
  like a physical window to everything that renders into it.

A window hint asks for behavior (resizable, full screen, a CPU side buffer to write pixels into) and may be
ignored where it does not apply. Creating windows beyond the first is only possible on desktop platforms; elsewhere
a window fills what the platform already provides (the app's surface, a canvas).

A window can take a file-drop callback: dropping files onto the window hands the app their paths, parsed from the
platform's drop format. Wayland and Windows will call it; no platform calls it yet.

A monitor describes what a physical window is shown on: its size in pixels and inches, orientation, refresh rate,
and its subpixel layout, for rendering that depends on it.

The application can ask for one of a small set of standard cursor shapes over a window (ECursorShape), which the
platform maps to its own cursors. Platforms without a pointer report the call unsupported.

The manager's loop can sleep instead of polling: `WindowManager_waitEvents` blocks the manager's thread until the
next event, a wakeup or a timeout, then dispatches what arrived; web refuses the blocking wait and headless returns
within 16 ms. `WindowManager_wakeup` is thread-safe, so another thread can end a wait, and a wakeup that arrives
before the wait is not lost. `Window_requestRedraw` wakes the owning manager so the next step draws.

## Input

Input devices are a generic set of buttons and axes. A button's state says whether it is up or down and whether it
changed this update; an axis holds its value; and both raise events as they change. Keyboards and mice are created
by the window that receives them; a custom device uses the same interface.

Keyboard keys are physical positions (scan codes on a QWERTY layout), not characters: the key named W is where W
is on QWERTY, whatever the layout prints on it. `Keyboard_remap` gives the character the user's layout puts there,
for showing a key in a settings screen, and text entry goes through the window's type character callback, never
through keys.

Polling a device's state can miss a press shorter than a frame; the events do not.

## Dynamic libraries and processes

Loading a library and spawning a child process exist only where the platform allows them: `SUPPORTS_DYNAMIC_LINKING`
and `SUPPORTS_PROCESS` say whether they do. Sandboxed targets (web, mobile) have neither.

## Extension registry

`platforms/extension.h` turns loaded libraries into one registry of named, versioned tables of function pointers.
An extension is data across the boundary: one `ExtensionInfo` (name, kind, version, capabilities, and an opaque
table the registry never reads through) plus the single entry symbol `OxcExtension_entry`. A module links nothing
and calls no core3 function directly: a shared library cannot bind to the symbols of the executable that loads
it, so everything core3 offers arrives through the `ExtensionHost` table the registry hands to the entry call.
Tables compiled into the binary register with `ExtensionRegistry_add`; a library goes in through
`ExtensionRegistry_load` (or `loadSystem` for an apk's search path), which calls the entry symbol and refuses
the module before it registers
when the entry is missing, the `structSize` layout guard does not match, or the `interfaceVersion` is outside the
range the loader states. A refusal carries the found version and the limit in the error so a log says which was
which. Loaded libraries stay open until the registry frees, and everything a module handed out dangles with them.
`ExtensionRegistry_find` answers by kind and capability, `findName` by name.

`ExtensionRegistry_load` resolves its path through `File_resolve`: with `isAppDir` against the app folder, without
it against the working directory; a relative path lands inside that folder and an absolute one must be inside it,
since `File_resolve` refuses to leave the folder it was given. `ExtensionRegistry_loadSystem` takes a bare library
name, path separators refused, and hands it to the OS loader's whole search path: `LD_LIBRARY_PATH` and the system
directories on linux, and LoadLibraryA's search order, the app's DLL directories and the system directories before
`PATH`, on windows. Any writable folder on those paths, or the working directory, can therefore supply a library.
Loading a library runs the native code it carries, so load modules only from places you trust and only when you
trust them.

## Network

TCP, UDP and the poll loop are non-blocking on every socket, with a WouldBlock error as the retry signal.
[docs/network.md](network.md) describes the contract; `include/platforms/network.h` is the API.

## Extended functions

A function whose name ends in `x` (`Log_debugx`, `Log_errorx`) is the extended form of one that takes an allocator:
it uses the platform's instead, for code that has no reason to choose.
