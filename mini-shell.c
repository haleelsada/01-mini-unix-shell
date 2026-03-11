#define _POSIX_C_SOURCE 200809L

#include<stdio.h>
#include<stdlib.h>
#include<string.h>
#include<unistd.h>
#include<signal.h>
#include<sys/wait.h>
#include<termios.h>
#include<fcntl.h>
#include<time.h>
#include<errno.h>
#include<bits/sigaction.h>

#define MAX_ARGS 128
#define MAX_LINE 1024
#define HISTORY_SIZE 100
#define PROMPT_COLOR "\033[95;40m"
#define RESET_COLOR  "\033[0m"
#define MAX_BG 128

char history[HISTORY_SIZE][MAX_LINE]={{'\0'}};
int history_count = 1;
int history_index = -1;

pid_t bg_pids[MAX_BG];
int bg_count = 0;

// SIGCHLD handler: reap all terminated children (non-blocking)
static void sigchld_handler(int sig) {
    (void)sig; // unused param 
    int saved_errno = errno;

    // Reap any children that have terminated 
    while (1) {
        pid_t pid = waitpid(-1, NULL, WNOHANG);

        if (pid <= 0)
            break; // 0 -> still running, -1 -> no more children or error 
        // We intentionally do not call non-async-safe functions here (like printf).
    }

    errno = saved_errno;
}

// Install handlers for SIGCHLD and ignore SIGINT in the shell process 
static void install_signal_handlers(void) {
    struct sigaction sa;

    // SIGCHLD: reap children; do not restart (SA_RESTART is fine too)
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigchld_handler;

    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP; // restart syscalls where appropriate

    if (sigaction(SIGCHLD, &sa, NULL) == -1) {
        perror("sigaction(SIGCHLD)");
        exit(1);
    }

    // Ignore SIGINT in the shell so Ctrl-C doesn't kill it
    struct sigaction sa_int;
    memset(&sa_int, 0, sizeof(sa_int));

    sa_int.sa_handler = SIG_IGN;
    sigemptyset(&sa_int.sa_mask);
    sa_int.sa_flags = SA_RESTART;

    if (sigaction(SIGINT, &sa_int, NULL) == -1) {
        perror("sigaction(SIGINT)");
        exit(1);
    }
}

void trim_newline(char *s) {
    s[strcspn(s, "\n")] = '\0';
}

int read_line(char *buf, size_t size) {
    struct termios old, raw;
    tcgetattr(STDIN_FILENO, &old);
    raw = old;

    raw.c_lflag &= ~(ICANON | ECHO);   // Disable canonical mode & echo
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);

    int len = 0;

    while (1) {
        char c = getchar();

        if (c == '\n') {    // ENTER key
            putchar('\n');
            break;
        }

        if (c == 127 || c == '\b') {   // BACKSPACE
            if (len > 0) {
                len--;
                printf("\b \b");
            }
            continue;
        }

        // Arrow keys begin with ESC sequence: 27, 91, X
        if (c == 27) {
            char c1 = getchar();
            char c2 = getchar();

            // Up arrow
            if (c1 == '[' && c2 == 'A') {
                if (history_count > 0) {
                    if (history_index < 0)
                        history_index = history_count - 1;
                    else if (history_index > 0)
                        history_index--;

                    // Clear current line
                    for (int k = 0; k < len; k++) printf("\b \b");

                    strcpy(buf, history[history_index]);
                    len = strlen(buf);

                    printf("%s", buf);
                }
            }
            if (c1 == '[' && c2 == 'B') {
                if (history_count > 0) {

                    // If user is not already inside history
                    if (history_index == -1) {
                        // nothing to show
                    } 
                    else if (history_index < history_count - 1) {
                        history_index++;
                    } 
                    else {
                        // At bottom, clear line
                        history_index = -1;

                        // Clear line on terminal
                        for (int k = 0; k < len; k++) printf("\b \b");

                        len = 0;
                        buf[0] = '\0';
                        continue;
                    }

                    // Clear current line
                    for (int k = 0; k < len; k++) printf("\b \b");

                    strcpy(buf, history[history_index]);
                    len = strlen(buf);

                    printf("%s", buf);
                }
                continue;
            }
            continue;
        }

        if (len < size - 1) {
            buf[len++] = c;
            putchar(c);
        }
    }

    buf[len] = '\0';

    tcsetattr(STDIN_FILENO, TCSANOW, &old);

    return len;
}

void get_short_dir(char *out) {
    char cwd[1024];
    getcwd(cwd, sizeof(cwd));

    int len = strlen(cwd);
    if (len <= 20) {
        strcpy(out, cwd);
    } else {
        sprintf(out, "...%s", cwd + (len - 20));
    }
}

void get_time_str(char *out) {
    time_t t = time(NULL);
    struct tm *tm_info = localtime(&t);
    strftime(out, 16, "%H:%M:%S", tm_info);
}

void handle_history(char* line){
    if (history_count < HISTORY_SIZE) {
            strcpy(history[history_count++], line);
    } 

    else {
        // shift history up
        for (int h = 1; h < HISTORY_SIZE; h++)
            strcpy(history[h - 1], history[h]);
        strcpy(history[HISTORY_SIZE - 1], line);
    }
}

void parser(char* line, char* args[]){
    int argc = 0;
    char *p = line;

    while (*p != '\0') {
        while (*p == ' ')
            p++; 

        if (*p == '\0')
            break; 
        
        // Handle Quoted strings
        if (*p == '\"') {
            p++;
            args[argc++] = p;

            while (*p && *p != '\"')
                p++;

            if (*p == '\"')
                *p++ = '\0';
        } 

        else {
            args[argc++] = p;
            while (*p && *p != ' ')
                p++;
        }

        if (*p)
            *p++ = '\0';
    }

    args[argc] = NULL;
}

void execute_ext_cmd(char* args[], int bg, char* ip_file, char* op_file){
    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        return;
    }

    if (pid == 0){
        
        struct sigaction sa_child;
        memset(&sa_child, 0, sizeof(sa_child));

        sa_child.sa_handler = SIG_DFL;
        sigemptyset(&sa_child.sa_mask);

        sa_child.sa_flags = 0;
        sigaction(SIGINT, &sa_child, NULL);
        
        if (bg) {
            setpgid(0, 0);   // Put this process in a new group
        }

        if (ip_file) {
            int fd = open(ip_file, O_RDONLY);
            dup2(fd, STDIN_FILENO);
            close(fd);
        }
        if (op_file) {
            int fd = open(op_file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            dup2(fd, STDOUT_FILENO);
            close(fd);
        }
        

        execvp(args[0], args);
        perror("execvp");
        exit(1);
    }

    else{
        if (!bg) {
            waitpid(pid, NULL, 0);
        } 
        else {
            bg_pids[bg_count++] = pid;
            printf("[background pid %d]\n", pid);
        }
    }
}

void execute_ext_cmd_pipe(char* left[], char* right[]){
    // Create pipe
        int pipefd[2];
        pipe(pipefd);

        
        if (pipe(pipefd) < 0) {
            perror("pipe");
            return;
        }
        // Fork left side
        pid_t pid1 = fork();
        if (pid1 == 0) {
            close(pipefd[0]);                     // close read end
            dup2(pipefd[1], STDOUT_FILENO);       // connect stdout → pipe write
            close(pipefd[1]);
            execvp(left[0], left);
            perror("exec left");
            exit(1);
        }

        // Fork right side
        pid_t pid2 = fork();
        if (pid2 == 0) {
            close(pipefd[1]);                     // close write end
            dup2(pipefd[0], STDIN_FILENO);        // connect stdin ← pipe read
            close(pipefd[0]);
            execvp(right[0], right);
            perror("exec right");
            exit(1);
        }

        // Parent closes both ends
        close(pipefd[0]);
        close(pipefd[1]);

        // Wait for both
        waitpid(pid1, NULL, 0);
        waitpid(pid2, NULL, 0);
}

int main(){
    char line[MAX_LINE];
    char* args[MAX_ARGS];

    install_signal_handlers();
    
    while(1){
        char shortdir[256];
        char timestr[16];

        get_short_dir(shortdir);
        get_time_str(timestr);

        printf(PROMPT_COLOR "%s ┃ %s ┃ " RESET_COLOR, shortdir, timestr);
        fflush(stdout);
        
        line[0] = '\0';
        history_index = -1;

        read_line(line, sizeof(line));

        //printf("%s", line);

        /*
        if (!fgets(line, sizeof(line), stdin))
            break;
        */

        handle_history(line);

        trim_newline(line);
        if (strlen(line) == 0)
            continue;

        /*
        int i = 0;
        char *token = strtok(line, " ");
        while (token && i < MAX_ARGS - 1) {
            args[i++] = token;
            token = strtok(NULL, " ");
        }
        args[i] = NULL;
        */

        // Built-in: cd and exit
        // Handle built-ins early
        if (strncmp(line, "exit", 4) == 0)
            break;

        if (strncmp(line, "cd ", 3) == 0) {
            char *path = line + 3;
            if (chdir(path) != 0)
                perror("cd");
            continue;
        }

        // bg command check
        // Detect background
        int background = 0;
        if (line[strlen(line)-1] == '&') {
            background = 1;
            line[strlen(line)-1] = '\0';
        }

        // pipeline cmd1 | cmd2
        char *pipepos = strchr(line, '|');

        if (pipepos) {
            *pipepos = '\0';
            char *left_cmd = line;
            char *right_cmd = pipepos + 1;
            char *left_args[MAX_ARGS], *right_args[MAX_ARGS];

            // Build left command

            parser(left_cmd, left_args);

            // Build right command
            
            parser(right_cmd, right_args);

            execute_ext_cmd_pipe(left_args, right_args);
            continue;
        }
        
        // parse for input / output files if redirection 
        char *ip_file = NULL, *op_file = NULL;
        char *redir_in = strchr(line, '<');
        char *redir_out = strchr(line, '>');

        if (redir_in) {
            *redir_in = '\0';
            ip_file = strtok(redir_in + 1, " ");
        }
        if (redir_out) {
            *redir_out = '\0';
            op_file = strtok(redir_out + 1, " ");
        }
        
        parser(line, args);

        execute_ext_cmd(args, background, ip_file, op_file);
    }

    return 0;
}