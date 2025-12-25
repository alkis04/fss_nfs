#!/bin/bash

if [ "$#" -ne 4 ]; 
    then echo "./fss_script.sh -p <path> -c <command>"
    exit 1
fi

if [ "$1" != "-p" ]; 
    then echo "./fss_script.sh -p <path> -c <command>"
    exit 1
fi

if [ "$3" != "-c" ]; 
    then echo "./fss_script.sh -p <path> -c <command>"
    exit 1
fi

case $4 in
listAll)
    if [ ! -f "$2" ]; then
        echo "Give a valid path to a log file" 
        exit 1
    fi

    prev_src=""
    grep -E "\[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\]" "$2" | 
    sort -k 2,2 -k 1,1r  -t ']' |  # sort by source and then timestamp in reverse 
    while read line;
    do
        cur_src=$(echo "$line" | cut -d ']' -f2 | cut -c3-)
        if [ "$cur_src" != "$prev_src" ]; then
            cur_trgt=$(echo "$line" | cut -d ']' -f3 | cut -c3-)
            cur_tmstamp=$(echo "$line" | cut -d ']' -f1 | cut -c2-)
            cur_status=$(echo "$line" | cut -d ']' -f6 | cut -c3-)

            echo "$cur_src -> $cur_trgt [Last Sync: $cur_tmstamp] [$cur_status]"
            prev_src=$cur_src
        fi
    done
    ;;
listMonitored)
    if [ ! -f "$2" ]; then
        echo "Give a valid path to a log file" 
        exit 1
    fi

    src_array=($(grep -e "Added directory" "$2" | sort -k 5,5 -u | cut -d ' ' -f5))
    trgt_array=($(grep -e "Added directory" "$2" | sort -k 7,7 -u | cut -d ' ' -f7))

    jobs_array=($(grep -E "\[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\]" "$2" |  
    sort -k 2,2 -k 1,1r  -t ']' | tr ' ' '|' | tr '\n' ' '))
    
    lst_sync_array=()

    prv_src=""
    for job in "${jobs_array[@]}"; do
        cur_src=$(echo "$job" | cut -d ']' -f2 | cut -c3-)

        if [ "$cur_src" != "$prv_src" ]; then
            lst_sync_array+=($(echo "$job" | cut -d ']' -f1 | cut -c2- | tr '|' ':'))
            prv_src=$cur_src
        fi
    done
    i=0
    n=0
    prv_src=""
    grep -e "Syncing" -e "Monitoring" "$2"| # syncing and monitoring started/stopped
    while read line;
    do
        operation=$(echo "$line" | cut -d ']' -f2 | cut -d ' ' -f2 )
        started_stopped=$(echo "$line" | cut -d ']' -f2 | cut -d ' ' -f3 )
        tmstamp=$(echo "$line" | cut -d ']' -f1 | cut -c2- | tr ' ' ':')

        if [ "$operation" == "Syncing" ]; then # convert syncing to monitoring started messages
            cur_src=$(echo "$line" | cut -d ']' -f2 | cut -d ' ' -f4 )
            echo "$n" "$tmstamp" Monitoring started "$cur_src"
        fi

        if [ "$operation" == "Monitoring" ]; then
            cur_src=$(echo "$line" | cut -d ']' -f2 | cut -d ' ' -f5 )
            echo "$n" "$tmstamp" "$operation" "$started_stopped" "$cur_src"
        fi
        n=$((n+1))
    done  | sort -k 5,5 -k 2,2r -k 1,1r |
    while read line;
    do
        # echo $line
        cur_src=$(echo "$line" | cut -d ' ' -f5 )
        started_stopped=$(echo "$line" | cut -d ' ' -f4)
        if [ "$cur_src" != "$prv_src" ]; then
            if [ "$started_stopped" == "started" ]; then
                echo "${src_array[i]} -> ${trgt_array[i]} [Last Sync: ${lst_sync_array[i]}]"
            fi
            prv_src=$cur_src
            i=$((i+1))
        fi
    done
    ;;
listStopped)
    if [ ! -f "$2" ]; then
        echo "Give a valid path to a log file" 
        exit 1
    fi

    src_array=($(grep -e "Added directory" "$2" | sort -k 5,5 -u | cut -d ' ' -f5))
    trgt_array=($(grep -e "Added directory" "$2" | sort -k 7,7 -u | cut -d ' ' -f7))

    jobs_array=($(grep -E "\[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\] \[[^]]+\]" "$2" |  
    sort -k 2,2 -k 1,1r  -t ']' | tr ' ' '|' | tr '\n' ' '))
    
    lst_sync_array=()

    prv_src=""
    for job in "${jobs_array[@]}"; do
        cur_src=$(echo "$job" | cut -d ']' -f2 | cut -c3-)

        if [ "$cur_src" != "$prv_src" ]; then
            lst_sync_array+=($(echo "$job" | cut -d ']' -f1 | cut -c2- | tr '|' ':'))
            prv_src=$cur_src
        fi
    done
    i=0
    n=0
    prv_src=""
    grep -e "Syncing" -e "Monitoring" "$2"| # syncing and monitoring started/stopped
    while read line;
    do
        operation=$(echo "$line" | cut -d ']' -f2 | cut -d ' ' -f2 )
        started_stopped=$(echo "$line" | cut -d ']' -f2 | cut -d ' ' -f3 )
        tmstamp=$(echo "$line" | cut -d ']' -f1 | cut -c2- | tr ' ' ':')

        if [ "$operation" == "Syncing" ]; then # convert syncing to monitoring started messages
            cur_src=$(echo "$line" | cut -d ']' -f2 | cut -d ' ' -f4 )
            echo "$n" "$tmstamp" Monitoring started "$cur_src"
        fi

        if [ "$operation" == "Monitoring" ]; then
            cur_src=$(echo "$line" | cut -d ']' -f2 | cut -d ' ' -f5 )
            echo "$n" "$tmstamp" "$operation" "$started_stopped" "$cur_src"
        fi
        n=$((n+1))
    done | sort -k 5,5 -k 2,2r -k 1,1r |
    while read line;
    do
        # echo $line
        cur_src=$(echo "$line" | cut -d ' ' -f5 )
        started_stopped=$(echo "$line" | cut -d ' ' -f4)
        if [ "$cur_src" != "$prv_src" ]; then
            if [ "$started_stopped" == "stopped" ]; then
                echo "${src_array[i]} -> ${trgt_array[i]} [Last Sync: ${lst_sync_array[i]}]"
            fi
            prv_src=$cur_src
            i=$((i+1))
        fi
    done
    ;;

purge)
    echo Deleting "$2"...
    rm -rf "$2"
    echo Purge complete.
    ;;
*)
    echo "<command>: listAll, listMonitored, listStopped, purge"
    exit 1
    ;;
esac
