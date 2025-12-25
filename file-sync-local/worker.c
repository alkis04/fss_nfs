#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "read_write.h"

#define CP_BUFFER_SZ 4096 
#define ERROR_BUFFER 4096

const char *exec_report_start = "EXEC_REPORT_START\nSTATUS: %s\nDETAILS: %d files copied, %d skipped\nERRORS:\n";
const char *exec_report_single = "EXEC_REPORT_START\nSTATUS: %s\nDETAILS: File: %s\nERRORS:\n";
const char *exec_report_end = "EXEC_REPORT_END\n";


/*
Errors will be saved in the following format in the error_buffer
file.xyz\0Error_descreption\0...
The function changes the error_buffer_ptr after the last \0 to continue writing from there
*/
void add_error(char **error_buffer, char **error_buffer_ptr, const char *fname, int err, char* custom_message)
{
    static int bytes_on_buffer = 0;
    static int error_buffer_size = ERROR_BUFFER;
    char *err_msg;
    if(custom_message)
        err_msg = custom_message;
    else
        err_msg = strerror(err);
    int len_fname = strlen(fname) + 1;
    int len_err = strlen(err_msg) + 1;
    if(bytes_on_buffer + len_fname + len_err > error_buffer_size)
    {
        error_buffer_size *= 2;
        *error_buffer = realloc(*error_buffer, error_buffer_size);
        *error_buffer_ptr = *error_buffer + bytes_on_buffer;
        if(!*error_buffer)
        {
            perror("realloc");
            exit(EXIT_FAILURE);
        }
    }
    bytes_on_buffer += len_fname + len_err;
    memcpy(*error_buffer_ptr, fname, len_fname);
    *error_buffer_ptr += len_fname;
    memcpy(*error_buffer_ptr, err_msg, len_err);
    *error_buffer_ptr += len_err;
}

// copies one flat file to another location
// returns 0 if there are no errors 
int fcopy(const char *src, const char *dst, char **error_buffer, char **error_buffer_ptr, const char *fname)
{
    int fsrc = open(src, O_RDONLY);
    if(fsrc == -1)
    {
        int err_saved = errno;
        add_error(error_buffer, error_buffer_ptr, fname, err_saved, NULL);
        return -1; 
    }
    mode_t mode = S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH;
    int fdst = open(dst, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if(fdst == -1)
    {
        int err_saved = errno;
        add_error(error_buffer, error_buffer_ptr, fname, err_saved, NULL);
        close(fsrc);
        return -1; 
    }

    ssize_t read_bytes, written_bytes;
    unsigned char buffer[CP_BUFFER_SZ];
    while((read_bytes = myread(fsrc, buffer, CP_BUFFER_SZ)) > 0)
    {
        written_bytes = mywrite(fdst, buffer, read_bytes);
        if(read_bytes != written_bytes)
        {
            add_error(error_buffer, error_buffer_ptr, fname, 0, "Write error");
            close(fsrc);
            close(fdst);
            return -1;
        }
    }
    if(read_bytes == -1)
    {
        add_error(error_buffer, error_buffer_ptr, fname, 0, "Read error");
        close(fsrc);
        close(fdst);
        return -1;
    }

    close(fsrc);
    close(fdst);
    return 0;
}

int main(int argc, char *argv[])
{
    // args: source, target/destination, fname, op
    // worker should be called only by manager     
    if(argc != 5)  { fprintf(stderr, "Arguments\n"); exit(EXIT_FAILURE); } // This should never happen if fss manager works correctly
    char *ssrc = argv[1]; // struct src 
    char *sdst = argv[2]; 
    char *fname = argv[3];
    char *op = argv[4];
    ssize_t n;
    char *error_buffer;
    int fsucceeded = 0, ftotal = 0; // copied successfully and total files
    error_buffer = calloc(ERROR_BUFFER, sizeof(char));
    char write_buffer[1024]; // this buffer will be used to write the bytes before sending to the pipe (stdout)
    if(!error_buffer)
    {
        // simple exec_report since it failed too early
        n = snprintf(write_buffer, sizeof(write_buffer), exec_report_start, "ERROR", 0, 0);
        if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){ perror("write"); exit(EXIT_FAILURE); }
        n = snprintf(write_buffer, sizeof(write_buffer), "- calloc: %s\n%s", strerror(errno), exec_report_end);
        if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){ perror("write"); exit(EXIT_FAILURE); }
        exit(EXIT_FAILURE);
    }
    char *error_buffer_ptr = error_buffer; // write in this pointer
    if(!strcmp(op, "FULL") && !strcmp(fname, "ALL")){ // FULL
        DIR *dsrc = opendir(ssrc); // dir src
        if(!dsrc)
        {
            free(error_buffer);
            n = snprintf(write_buffer, sizeof(write_buffer), exec_report_start, "ERROR", 0, 0);
            if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){ perror("write"); exit(EXIT_FAILURE); }
            n = snprintf(write_buffer, sizeof(write_buffer), "- opendir: %s\n%s", strerror(errno), exec_report_end);
            if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){ perror("write"); exit(EXIT_FAILURE); }
            free(error_buffer);
            exit(EXIT_FAILURE);
        }
        struct dirent *dir;     // tmp strcut dir 
        while((dir = readdir(dsrc)))
        {
            if(!strcmp(dir->d_name, ".") || !strcmp(dir->d_name, ".."))
                continue;

            char fpath_src[PATH_MAX];
            snprintf(fpath_src, PATH_MAX, "%s/%s", ssrc, dir->d_name);
            struct stat sstat; 
            if(stat(fpath_src, &sstat)){ // 0 on success
                int err_saved = errno;
                add_error(&error_buffer, &error_buffer_ptr, dir->d_name, err_saved, NULL);
                ++ftotal; 
                continue; 
            }
            if(S_ISREG(sstat.st_mode))
            {
                ++ftotal;
                // copy the file
                char fpath_dst[PATH_MAX];
                snprintf(fpath_dst, PATH_MAX, "%s/%s", sdst, dir->d_name); // same name
                // printf("copying: %s to %s\n", fpath_src, fpath_dst); 

                int v = fcopy(fpath_src, fpath_dst, &error_buffer, &error_buffer_ptr, dir->d_name);
                if(!v)  // 0 if no errors
                    ++fsucceeded; // increase the counter 
            }
        }

        closedir(dsrc);
    }
    else if(!strcmp(op, "ADDED") || ! strcmp(op, "MODIFIED")) // ADDED or MODIFIED both copy the file to the target
    {
        // copy the file
        char fpath_src[PATH_MAX], fpath_dst[PATH_MAX];
        ++ftotal;
        snprintf(fpath_src, PATH_MAX, "%s/%s", ssrc, fname);
        snprintf(fpath_dst, PATH_MAX, "%s/%s", sdst, fname); // same name in the target dir
        int v = fcopy(fpath_src, fpath_dst, &error_buffer, &error_buffer_ptr, fname);
        if(!v)
            ++fsucceeded;
    }
    else if(!strcmp(op, "DELETED")) // DELETED
    {
        // delete the file
        char fpath_del[PATH_MAX];
        snprintf(fpath_del, PATH_MAX, "%s/%s", sdst, fname);
        ++ftotal;
        if(unlink(fpath_del) == -1) // delete the file with the same filename in the dst folder
        {
            int err_saved = errno;
            add_error(&error_buffer, &error_buffer_ptr, fname, err_saved, NULL);
        }
        else
            ++fsucceeded;
    }
    else
    {
        // This should never happen if fss manager uses worker correctly
        fprintf(stderr, "Arguments\n");
        exit(EXIT_FAILURE);
    }

    // Print exec_report on stdout
    if(!strcmp(op, "FULL") && !strcmp(fname, "ALL"))
    {
        if(ftotal == fsucceeded)
        {
            // printf(exec_report_start, "SUCCESS", fsucceeded, ftotal-fsucceeded);
            n = snprintf(write_buffer, sizeof(write_buffer), exec_report_start, "SUCCESS", fsucceeded, ftotal-fsucceeded);
            if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){free(error_buffer); perror("write"); exit(EXIT_FAILURE); }
        }
        else if(fsucceeded > 0)
        {
            // printf(exec_report_start, "PARTIAL", fsucceeded, ftotal-fsucceeded);
            n = snprintf(write_buffer, sizeof(write_buffer), exec_report_start, "PARTIAL", fsucceeded, ftotal-fsucceeded);
            if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){free(error_buffer); perror("write"); exit(EXIT_FAILURE); }
        }
        else
        {
            // printf(exec_report_start, "ERROR", fsucceeded, ftotal-fsucceeded);
            n = snprintf(write_buffer, sizeof(write_buffer), exec_report_start, "ERROR", fsucceeded, ftotal-fsucceeded);
            if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){free(error_buffer); perror("write"); exit(EXIT_FAILURE); }
        }
    }
    else
    {
        if(ftotal == fsucceeded)
        {
            // printf(exec_report_single, "SUCCESS", fname);
            n = snprintf(write_buffer, sizeof(write_buffer), exec_report_single, "SUCCESS", fname);
            if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){free(error_buffer); perror("write"); exit(EXIT_FAILURE); }
        }
        else if(fsucceeded > 0)
        {
            // printf(exec_report_single, "PARTIAL", fname);
            n = snprintf(write_buffer, sizeof(write_buffer), exec_report_single, "PARTIAL", fname);
            if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){ free(error_buffer); perror("write"); exit(EXIT_FAILURE); }
        }
        else
        {
            // printf(exec_report_single, "ERROR", fname);
            n = snprintf(write_buffer, sizeof(write_buffer), exec_report_single, "ERROR", fname);
            if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){ free(error_buffer); perror("write"); exit(EXIT_FAILURE); }
        }
    }
        
    if(error_buffer[0])
    {
        char *err_print = error_buffer;
        while(err_print < error_buffer_ptr)
        {
            size_t len_print = strlen(err_print) + 1;
            // printf("- File %s: ", err_print);
            n = snprintf(write_buffer, sizeof(write_buffer), "- File %s: ", err_print);
            if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){ free(error_buffer); perror("write"); exit(EXIT_FAILURE); }
            err_print += len_print;

            len_print = strlen(err_print) + 1;
            // printf("%s\n", err_print);
            n = snprintf(write_buffer, sizeof(write_buffer), "%s\n", err_print);
            if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){ free(error_buffer); perror("write"); exit(EXIT_FAILURE); }
            err_print += len_print;
        }
    }
    // printf("%s", exec_report_end);
    n = snprintf(write_buffer, sizeof(write_buffer), "%s", exec_report_end);
    if(mywrite(STDOUT_FILENO, write_buffer, n) <= 0){ free(error_buffer); perror("write"); exit(EXIT_FAILURE); }
    
    free(error_buffer);
    exit(EXIT_SUCCESS);
}
