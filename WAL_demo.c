#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

#define WAL_FILE "wal.log"
#define DB_FILE  "db.txt"
#define MAX_LINE 256

void write_wal_sync(const char *key, const char *value) {
    int fd = open(WAL_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) {
        perror("open wal.log");
        exit(EXIT_FAILURE);
    }

    char buf[MAX_LINE];
    int len = snprintf(buf, sizeof(buf), "%s %s 0\n", key, value);

    if (write(fd, buf, len) != len) {
        perror("write wal.log");
        close(fd);
        exit(EXIT_FAILURE);
    }

    if (fsync(fd) != 0) {
        perror("fsync wal.log");
    }

    close(fd);
    printf("[SYNC] WAL entry written: %s -> %s\n", key, value);
}

void write_wal_nosync(const char *key, const char *value) {
    int fd = open(WAL_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) {
        perror("open wal.log");
        exit(EXIT_FAILURE);
    }

    char buf[MAX_LINE];
    int len = snprintf(buf, sizeof(buf), "%s %s 0\n", key, value);

    if (write(fd, buf, len) != len) {
        perror("write wal.log");
        close(fd);
        exit(EXIT_FAILURE);
    }
    close(fd);
    printf("[NO-SYNC] WAL entry written: %s -> %s\n", key, value);
}

void recover_db() {
    int wal_fd = open(WAL_FILE, O_RDWR);
    if (wal_fd < 0) {
        perror("open wal.log");
        return;
    }

    int db_fd = open(DB_FILE, O_RDWR | O_CREAT, 0644);
    if (db_fd < 0) {
        perror("open db.txt");
        close(wal_fd);
        return;
    }

    char line[MAX_LINE];
    ssize_t n;
    off_t offset = 0;

    while ((n = pread(wal_fd, line, sizeof(line)-1, offset)) > 0) {
        line[n] = '\0';
        char key[MAX_LINE], value[MAX_LINE], flag[8];
        int consumed = 0;

        if (sscanf(line, "%s %s %s%n", key, value, flag, &consumed) == 3) {
            if (strcmp(flag, "0") == 0) {
                struct stat st;
                fstat(db_fd, &st);
                off_t db_size = st.st_size;

                char *db_buf = malloc(db_size + 1);
                lseek(db_fd, 0, SEEK_SET);
                read(db_fd, db_buf, db_size);
                db_buf[db_size] = '\0';

                int found = 0;
                char new_db[MAX_LINE * 1024];
                new_db[0] = '\0';

                char *line_ptr = strtok(db_buf, "\n");
                while (line_ptr) {
                    char db_key[MAX_LINE], db_val[MAX_LINE];
                    sscanf(line_ptr, "%s %s", db_key, db_val);
                    if (strcmp(db_key, key) == 0) {
                        snprintf(new_db + strlen(new_db), sizeof(new_db)-strlen(new_db), "%s %s\n", key, value);
                        found = 1;
                    } else {
                        strncat(new_db, line_ptr, sizeof(new_db)-strlen(new_db)-2);
                        strncat(new_db, "\n", sizeof(new_db)-strlen(new_db)-1);
                    }
                    line_ptr = strtok(NULL, "\n");
                }

                if (!found) {
                    snprintf(new_db + strlen(new_db), sizeof(new_db)-strlen(new_db), "%s %s\n", key, value);
                }

                ftruncate(db_fd, 0);
                lseek(db_fd, 0, SEEK_SET);
                write(db_fd, new_db, strlen(new_db));
                fsync(db_fd);

                free(db_buf);

                off_t flag_pos = offset + strlen(key) + 1 + strlen(value) + 1;
                lseek(wal_fd, flag_pos, SEEK_SET);
                write(wal_fd, "1", 1);
                fsync(wal_fd);

                printf("Recovered entry: %s -> %s\n", key, value);
            }
        }

        char *newline = strchr(line, '\n');
        if (newline) {
            offset += (newline - line) + 1;
        } else {
            break;
        }
    }

    close(wal_fd);
    close(db_fd);
    printf("Recovery complete.\n");
}

void display() {
    char buf[MAX_LINE];

    printf("---- WAL LOG ----\n");
    int wal_fd = open(WAL_FILE, O_RDONLY);
    if (wal_fd >= 0) {
        ssize_t n;
        while ((n = read(wal_fd, buf, sizeof(buf)-1)) > 0) {
            buf[n] = '\0';
            printf("%s", buf);
        }
        close(wal_fd);
    }

    printf("\n---- DB FILE ----\n");
    int db_fd = open(DB_FILE, O_RDONLY);
    if (db_fd >= 0) {
        ssize_t n;
        while ((n = read(db_fd, buf, sizeof(buf)-1)) > 0) {
            buf[n] = '\0';
            printf("%s", buf);
        }
        close(db_fd);
    }
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        printf("Usage: %s <write/write-nosync/crash-after-wal/recover/display> [key] [value]\n", argv[0]);
        return 1;
    }

    if (strcmp(argv[1], "write") == 0 && argc == 4) {
        write_wal_sync(argv[2], argv[3]);
        recover_db();
    } else if (strcmp(argv[1], "write-nosync") == 0 && argc == 4) {
        write_wal_nosync(argv[2], argv[3]);
        recover_db();
    } else if (strcmp(argv[1], "crash-after-wal") == 0 && argc == 4) {
        write_wal_sync(argv[2], argv[3]);
        printf("Simulating crash... exiting before applying to db.txt!\n");
        exit(1);
    } else if (strcmp(argv[1], "recover") == 0) {
        recover_db();
    } else if (strcmp(argv[1], "display") == 0) {
        display();
    } else {
        printf("Invalid command or missing arguments.\n");
    }

    return 0;
}