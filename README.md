# File Synchronization Systems

A collection of Unix/Linux file synchronization utilities implemented in C, demonstrating core systems programming concepts including process management, inter-process communication, multithreading, and network programming.

## Projects

## [File Sync Local](./file-sync-local/)

A **local file synchronization system** using processes and pipes. Features:
- Real-time directory monitoring with `inotify`
- Multi-process architecture with worker process pool
- Named pipe communication for console control
- Full directory synchronization with incremental updates

## [File Sync Network](./file-sync-network/)

A **network-based file synchronization system** using sockets and threads. Features:
- Distributed client-server architecture
- Multi-threaded worker pool with producer-consumer pattern
- TCP socket communication for file transfers
- Support for synchronization across multiple remote hosts

## Building

Each project can be built independently using the provided Makefiles:

```bash
make -C file-sync-local
make -C file-sync-network
```

---
* The project was developed as part of Systems Programming course at University of Athens, demonstrating the use of operating system concepts.*
