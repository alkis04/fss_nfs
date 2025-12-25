# File Sync Local

A local file synchronization system using processes, pipes, and inotify for real-time directory monitoring.

## Build

```bash
make
```

## Run Example

```bash
./fss_manager -l manager.log -c config.txt -n 4

./fss_console -l console.log
```

### Example config.txt

```
/home/user/source1 /home/user/backup1
/home/user/source2 /home/user/backup2
```

### Console Commands

```bash
add /path/to/source /path/to/target   
stop /path/to/source                  
status                                
shutdown                              
```

### Script Usage

```bash
chmod +x fss_script.sh
./fss_script.sh -p manager.log -c listAll
./fss_script.sh -p manager.log -c listMonitored
```