#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <dirent.h>
#include <signal.h>

#define MAX_LINE 1024
#define MAX_TOKENS 128

int tokenize(char *line, char *tokens[]) {
    int count = 0;
    char *token = strtok(line, " \t\n");

    while (token != NULL && count < MAX_TOKENS) {
        if (token[0] == '#') break;
        tokens[count++] = token;
        token = strtok(NULL, " \t\n");
    }
    tokens[count] = NULL;
    return count;
}

int change_dir(char *args[]) {
    if (args[1] == NULL) return chdir(getenv("HOME"));
    if (args[2] != NULL) {
        fprintf(stderr, "cd: too many arguments\n");
        return -1;
    }
    return chdir(args[1]);
}

int print_working_dir() {
    char cwd[MAX_LINE];
    if (getcwd(cwd, sizeof(cwd))) {
        printf("%s\n", cwd);
        return 0;
    }
    return -1;
}

int search_path(char *cmd, char *result) {
    char *paths[] = {"/usr/local/bin", "/usr/bin", "/bin"};
    for (int i = 0; i < 3; i++) {
        snprintf(result, MAX_LINE, "%s/%s", paths[i], cmd);
        if (access(result, X_OK) == 0) return 1;
    }
    return 0;
}

int which(char *args[]) {
    if (!args[1] || args[2]) return -1;

    char path[MAX_LINE];
    if (search_path(args[1], path)) {
        printf("%s\n", path);
        return 0;
    }
    return -1;
}

void exec_command(char *args[]) {
    char path[MAX_LINE];

    if (strchr(args[0], '/')) {
        execv(args[0], args);
    } else {
        if (search_path(args[0], path)) {
            execv(path, args);
        }
    }
    perror("exec failed");
    exit(1);
}

int has_wildcard(char *s) {
    return strchr(s, '*') != NULL;
}

int match_pattern(const char *pattern, const char *name) {
    const char *star = strchr(pattern, '*');

    if (star == NULL) {
        return strcmp(pattern, name) == 0;
    }

    int prefix_len = (int)(star - pattern);
    const char *suffix = star + 1;
    int suffix_len = (int)strlen(suffix);
    int name_len = (int)strlen(name);

    if (name_len < prefix_len + suffix_len) {
        return 0;
    }

    if (strncmp(pattern, name, prefix_len) != 0) {
        return 0;
    }

    if (suffix_len > 0 && strcmp(name + name_len - suffix_len, suffix) != 0) {
        return 0;
    }

    return 1;
}

int compare_strings(const void *a, const void *b) {
    const char *const *sa = (const char *const *)a;
    const char *const *sb = (const char *const *)b;
    return strcmp(*sa, *sb);
}

char *copy_string(const char *s) {
    char *copy = malloc(strlen(s) + 1);
    if (copy == NULL) {
        perror("malloc failed");
        exit(1);
    }
    strcpy(copy, s);
    return copy;
}

void expand_wildcards(char *args[]) {
    char *expanded[MAX_TOKENS];
    int out = 0;

    for (int i = 0; args[i] != NULL && out < MAX_TOKENS - 1; i++) {
        if (!has_wildcard(args[i])) {
            expanded[out++] = args[i];
            continue;
        }

        char *slash = strrchr(args[i], '/');
        char dirpath[MAX_LINE];
        char *pattern;

        if (slash != NULL) {
            int dir_len = (int)(slash - args[i]);
            if (dir_len == 0) {
                strcpy(dirpath, "/");
            } else {
                strncpy(dirpath, args[i], dir_len);
                dirpath[dir_len] = '\0';
            }
            pattern = slash + 1;
        } else {
            strcpy(dirpath, ".");
            pattern = args[i];
        }

        DIR *dir = opendir(dirpath);
        if (dir == NULL) {
            expanded[out++] = args[i];
            continue;
        }

        char *matches[MAX_TOKENS];
        int match_count = 0;
        struct dirent *entry;

        while ((entry = readdir(dir)) != NULL && out < MAX_TOKENS - 1) {
            char *name = entry->d_name;

            if (pattern[0] != '.' && name[0] == '.') {
                continue;
            }

            if (match_pattern(pattern, name)) {
                char fullpath[MAX_LINE];


                 if (slash != NULL) {
                int needed = snprintf(fullpath, sizeof(fullpath), "%s/%s", dirpath, name);
                if (needed < 0 || needed >= (int)sizeof(fullpath)) {
                    continue;
                }
                    matches[match_count++] = copy_string(fullpath);
                } else {
                    matches[match_count++] = copy_string(name);
                }

                if (match_count >= MAX_TOKENS - 1) {
                    break;
                }

            }
        }

        closedir(dir);

        if (match_count == 0) {
            expanded[out++] = args[i];
        } else {
            qsort(matches, match_count, sizeof(char *), compare_strings);
            for (int m = 0; m < match_count && out < MAX_TOKENS - 1; m++) {
                expanded[out++] = matches[m];
            }
        }
    }

    expanded[out] = NULL;

    for (int i = 0; i <= out; i++) {
        args[i] = expanded[i];
    }
}

void redirection(char *args[]) {
    char *clean_args[MAX_TOKENS];
    int j = 0;

    for (int i = 0; args[i] != NULL; i++) {
        if (strcmp(args[i], ">") == 0) {
            if (args[i + 1] == NULL ||
                strcmp(args[i + 1], ">") == 0 ||
                strcmp(args[i + 1], "<") == 0 ||
                strcmp(args[i + 1], "|") == 0) {
                fprintf(stderr, "syntax error near >\n");
                exit(1);
            }

            int fd = open(args[i + 1], O_WRONLY | O_CREAT | O_TRUNC, 0640);
            if (fd < 0) {
                perror("open failed");
                exit(1);
            }

            dup2(fd, STDOUT_FILENO);
            close(fd);
            i++;
        } else if (strcmp(args[i], "<") == 0) {
            if (args[i + 1] == NULL ||
                strcmp(args[i + 1], ">") == 0 ||
                strcmp(args[i + 1], "<") == 0 ||
                strcmp(args[i + 1], "|") == 0) {
                fprintf(stderr, "syntax error near <\n");
                exit(1);
            }

            int fd = open(args[i + 1], O_RDONLY);
            if (fd < 0) {
                perror("open failed");
                exit(1);
            }

            dup2(fd, STDIN_FILENO);
            close(fd);
            i++;
        } else {
            clean_args[j++] = args[i];
        }
    }

    clean_args[j] = NULL;

    for (int k = 0; k <= j; k++) {
        args[k] = clean_args[k];
    }
}

int is_builtin(char *cmd) {
    return strcmp(cmd, "cd") == 0 ||
           strcmp(cmd, "pwd") == 0 ||
           strcmp(cmd, "which") == 0 ||
           strcmp(cmd, "exit") == 0;
}

int run_builtin(char *args[]) {

    if (strcmp(args[0], "cd") == 0) {
        return change_dir(args);
    }

    if (strcmp(args[0], "pwd") == 0) {
        return print_working_dir();
    }

    if (strcmp(args[0], "which") == 0) {
        return which(args);
    }

    if (strcmp(args[0], "exit") == 0) {
        exit(0);
    }

    return -1;
    
}

int job_contains_exit(char *tokens[], int count) {
    for (int i = 0; i < count; i++) {
        if (tokens[i] != NULL && strcmp(tokens[i], "exit") == 0) {
            return 1;
        }
    }
    return 0;
}

int execute_pipeline(char *tokens[], int count, int interactive) {
    char **commands[MAX_TOKENS];
    int num_commands = 0;
    int should_exit_shell = job_contains_exit(tokens, count);

    commands[num_commands++] = tokens;

    for (int i = 0; i < count; i++) {
        if (strcmp(tokens[i], "|") == 0) {
            tokens[i] = NULL;
            commands[num_commands++] = &tokens[i + 1];
        }
    }

    for (int i = 0; i < num_commands; i++) {
    if (commands[i][0] == NULL) {
        fprintf(stderr, "syntax error: empty command\n");
        return 0;
    }
}

    int pipe_count = num_commands - 1;
    int pipes[MAX_TOKENS][2];

    for (int i = 0; i < pipe_count; i++) {
        if (pipe(pipes[i]) < 0) {
            perror("pipe failed");
            return 0;
        }
    }

    pid_t pids[MAX_TOKENS];

    for (int i = 0; i < num_commands; i++) {
        pids[i] = fork();

        if (pids[i] < 0) {
            perror("fork failed");
            return 0;
        }

        if (pids[i] == 0) {
            if (i > 0) {
                dup2(pipes[i - 1][0], STDIN_FILENO);
            } else if (!interactive) {
                int devnull = open("/dev/null", O_RDONLY);
                if (devnull < 0) {
                    perror("open /dev/null failed");
                    exit(1);
                }
                dup2(devnull, STDIN_FILENO);
                close(devnull);
            }

            if (i < pipe_count) {
                dup2(pipes[i][1], STDOUT_FILENO);
            }

            for (int j = 0; j < pipe_count; j++) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }

            redirection(commands[i]);

        

            expand_wildcards(commands[i]);

            

            if (is_builtin(commands[i][0])) {
                int result = run_builtin(commands[i]);
                exit(result == 0 ? 0 : 1);
            }

            exec_command(commands[i]);
        }
    }

    for (int i = 0; i < pipe_count; i++) {
        close(pipes[i][0]);
        close(pipes[i][1]);
    }

    int status = 0;
    for (int i = 0; i < num_commands; i++) {
        if (i == num_commands - 1) {
            waitpid(pids[i], &status, 0);
        } else {
            waitpid(pids[i], NULL, 0);
        }
    }

    if (interactive) {
        if (WIFEXITED(status) && WEXITSTATUS(status) != 0) {
            printf("Exited with status %d\n", WEXITSTATUS(status));
        } else if (WIFSIGNALED(status)) {
            printf("Terminated by signal %s\n", strsignal(WTERMSIG(status)));
        }
    }

    return should_exit_shell;
}

int main(int argc, char *argv[]) {
    int interactive = 0;
    int fd = STDIN_FILENO;

    char input_buffer[MAX_LINE];
    int buffered = 0;

    if (argc == 1) {
        if (isatty(STDIN_FILENO)) interactive = 1;
    } else if (argc == 2) {
        fd = open(argv[1], O_RDONLY);
        if (fd < 0) {
            perror("file open failed");
            exit(1);
        }
    } else {
        fprintf(stderr, "Usage: ./mysh [file]\n");
        exit(1);
    }

    if (interactive) printf("Welcome to my shell!\n");

    while (1) {
        if (interactive) {
            char cwd[MAX_LINE];
            getcwd(cwd, sizeof(cwd));

            char *home = getenv("HOME");
            if (home && strstr(cwd, home) == cwd) {
                printf("~%s$ ", cwd + strlen(home));
            } else {
                printf("%s$ ", cwd);
            }
            fflush(stdout);
        }

        char *newline = NULL;

        while ((newline = memchr(input_buffer, '\n', buffered)) == NULL) {
            if (buffered >= MAX_LINE - 1) {
                fprintf(stderr, "input line too long\n");
                buffered = 0;
                break;
            }

            int n = read(fd, input_buffer + buffered, MAX_LINE - 1 - buffered);
            if (n < 0) {
                perror("read failed");
                exit(1);
            }

            if (n == 0) {
                if (buffered == 0) {
                    goto done;
                }
                break;
            }

            buffered += n;
        }

        if (buffered == 0) {
            continue;
        }

        char line[MAX_LINE];
        int line_len;

        newline = memchr(input_buffer, '\n', buffered);

        if (newline != NULL) {
            line_len = (int)(newline - input_buffer);
            memcpy(line, input_buffer, line_len);
            line[line_len] = '\0';

            int remaining = buffered - (line_len + 1);
            memmove(input_buffer, newline + 1, remaining);
            buffered = remaining;
        } else {
            memcpy(line, input_buffer, buffered);
            line[buffered] = '\0';
            line_len = buffered;
            buffered = 0;
        }

        if (line_len == 0) {
            continue;
        }

        char *tokens[MAX_TOKENS];
        int count = tokenize(line, tokens);
        if (count == 0) continue;

        int has_pipe = 0;
        int has_redirection = 0;

        for (int i = 0; i < count; i++) {
            if (strcmp(tokens[i], "|") == 0) {
                has_pipe = 1;
            }
            if (strcmp(tokens[i], "<") == 0 || strcmp(tokens[i], ">") == 0) {
                has_redirection = 1;
            }
        }

        if (strcmp(tokens[0], "cd") == 0 && !has_pipe && !has_redirection) {
            if (change_dir(tokens) != 0) {
                perror("cd failed");
            }
            continue;
        }

        if (strcmp(tokens[0], "exit") == 0 && count == 1) {
            break;
        }

        if (execute_pipeline(tokens, count, interactive)) {
            break;
            
        }
    }

done:
    if (interactive) printf("Exiting my shell.\n");

    if (fd != STDIN_FILENO) close(fd);
    return 0;
    
}