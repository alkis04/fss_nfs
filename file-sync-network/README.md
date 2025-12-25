# File Sync Network

A network-based file synchronization system using TCP sockets and POSIX threads for distributed file transfers.

## Build

```bash
make
```

## Run Example

```bash
./nfs_client -p 5000

./nfs_client -p 5001

./nfs_manager -l manager.log -c config.txt -n 4 -p 6000 -b 100

./nfs_console -l console.log -h 127.0.0.1 -p 6000
```

### Example config.txt

```
127.0.0.1:5000:/home/user/source 127.0.0.1:5001:/home/user/target
```

### Console Commands

```bash
add 192.168.1.10:5000:/data /local/backup  
cancel /data                               
shutdown                                   
```