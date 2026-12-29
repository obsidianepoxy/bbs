/*
 * bbs — a tiny telnet bulletin board.
 *
 * One C file, no dependencies. Listens on a port, forks a child per caller,
 * and gives them an ANSI menu: message board, who's online, a door game.
 *
 *   cc -O2 -o bbs bbs.c
 *   ./bbs 2323
 *   telnet localhost 2323      (or: nc localhost 2323)
 */

#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_PORT 2323
#define LINE_MAX_LEN 400
#define BOARD_FILE "board.txt"
#define WHO_FILE "who.txt"

/* ---------- output helpers ---------- */

static void out(int fd, const char *s) {
    size_t len = strlen(s);
    while (len > 0) {
        ssize_t n = send(fd, s, len, 0);
        if (n <= 0) return;
        s += n;
        len -= (size_t)n;
    }
}

static void out_line(int fd, const char *s) {
    out(fd, s);
    out(fd, "\r\n");
}

/* Read one line, stripping telnet negotiation and CR/LF. Returns 0 on EOF. */
static int read_line(int fd, char *buf, size_t cap) {
    size_t i = 0;
    int saw_any = 0;

    for (;;) {
        unsigned char c;
        ssize_t n = recv(fd, &c, 1, 0);
        if (n <= 0) {
            if (i == 0 && !saw_any) return 0;
            break;
        }
        saw_any = 1;

        if (c == 0xFF) { /* telnet IAC: swallow the next two bytes */
            unsigned char skip[2];
            if (recv(fd, skip, 2, 0) <= 0) break;
            continue;
        }
        if (c == '\n' || c == '\r') {
            if (i == 0) continue;
            break;
        }
        if (c == 8 || c == 127) { /* backspace */
            if (i > 0) { i--; out(fd, "\b \b"); }
            continue;
        }
        if (i + 1 < cap) {
            buf[i++] = (char)c;
            send(fd, &c, 1, 0); /* echo */
        }
    }
    buf[i] = '\0';
    return 1;
}

/* ---------- who's online (a plain text file, good enough) ---------- */

static void who_add(const char *name) {
    FILE *f = fopen(WHO_FILE, "a");
    if (f) { fprintf(f, "%s\n", name); fclose(f); }
}

static void who_remove(const char *name) {
    FILE *in = fopen(WHO_FILE, "r");
    if (!in) return;
    FILE *tmp = fopen("who.tmp", "w");
    if (!tmp) { fclose(in); return; }

    char line[128];
    while (fgets(line, sizeof line, in)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] && strcmp(line, name) != 0) fprintf(tmp, "%s\n", line);
    }
    fclose(in);
    fclose(tmp);
    rename("who.tmp", WHO_FILE);
}

/* ---------- message board ---------- */

static void board_read(int fd) {
    FILE *f = fopen(BOARD_FILE, "r");
    if (!f) {
        out_line(fd, "\r\n  no messages yet. be the first.\r\n");
        return;
    }
    char line[1024];
    int count = 0;
    out(fd, "\r\n  --- message board ---\r\n");
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!line[0]) continue;
        char *p1 = strchr(line, '|');
        if (!p1) continue;
        *p1 = '\0';
        char *p2 = strchr(p1 + 1, '|');
        if (!p2) continue;
        *p2 = '\0';

        long ts = atol(line);
        time_t t = (time_t)ts;
        char when[64];
        struct tm *tm = localtime(&t);
        if (tm) strftime(when, sizeof when, "%d %b %Y %H:%M", tm);
        else strcpy(when, "???");

        char row[1200];
        snprintf(row, sizeof row, "  [%s] %-12s %s", when, p1 + 1, p2 + 1);
        out_line(fd, row);
        count++;
    }
    fclose(f);
    if (count == 0) out_line(fd, "  (empty)");
    char tail[64];
    snprintf(tail, sizeof tail, "  %d message%s.\r\n", count, count == 1 ? "" : "s");
    out(fd, tail);
}

static void board_post(int fd, const char *name) {
    char text[LINE_MAX_LEN];
    out(fd, "\r\n  your message (max 400 chars):\r\n  > ");
    if (!read_line(fd, text, sizeof text)) return;

    char *p = text;
    while (*p == ' ') p++;
    if (*p == '\0') { out_line(fd, "  empty. nothing posted."); return; }

    FILE *f = fopen(BOARD_FILE, "a");
    if (!f) { out_line(fd, "  could not write the board."); return; }
    fprintf(f, "%ld|%s|%s\n", (long)time(NULL), name, p);
    fclose(f);
    out_line(fd, "  posted. nice one.");
}

/* ---------- door game: guess the number ---------- */

static void door_game(int fd) {
    srand((unsigned)(time(NULL) ^ (long)getpid()));
    int secret = rand() % 100 + 1;
    int tries = 0;
    char line[64];

    out_line(fd, "\r\n  --- door game: GUESS THE NUMBER ---");
    out_line(fd, "  i'm thinking of a number from 1 to 100. ten tries.");

    for (tries = 1; tries <= 10; tries++) {
        char prompt[64];
        snprintf(prompt, sizeof prompt, "  try %2d/10 > ", tries);
        out(fd, prompt);
        if (!read_line(fd, line, sizeof line)) return;
        if (line[0] == 'q' || line[0] == 'Q') { out_line(fd, "  fine, the number stays a secret."); return; }
        int guess = atoi(line);
        if (guess == 0) { out_line(fd, "  that's not a number."); continue; }
        if (guess < secret) out_line(fd, "  higher.");
        else if (guess > secret) out_line(fd, "  lower.");
        else {
            char win[96];
            snprintf(win, sizeof win, "  got it in %d. the number was %d.", tries, secret);
            out_line(fd, win);
            return;
        }
    }
    char lose[96];
    snprintf(lose, sizeof lose, "  out of tries. it was %d. next time.", secret);
    out_line(fd, lose);
}

/* ---------- the caller's session ---------- */

static void banner(int fd) {
    out(fd, "\r\n");
    out_line(fd, "  \033[32m==============================================\033[0m");
    out_line(fd, "  \033[1;32m  OBSIDIANEPOXY PUBLIC ACCESS UNIX\033[0m");
    out_line(fd, "  \033[32m  a bulletin board, running in 2026 for some reason\033[0m");
    out_line(fd, "  \033[32m==============================================\033[0m");
    out_line(fd, "");
}

static void menu(int fd) {
    out_line(fd, "");
    out_line(fd, "  \033[1;33m[M]\033[0m message board   \033[1;33m[P]\033[0m post a message");
    out_line(fd, "  \033[1;33m[W]\033[0m who's online   \033[1;33m[G]\033[0m door game");
    out_line(fd, "  \033[1;33m[Q]\033[0m log off");
    out(fd, "  \033[1;32m>\033[0m ");
}

static void session(int fd) {
    char name[64] = "guest";
    char line[LINE_MAX_LEN];

    banner(fd);
    out(fd, "  what should we call you? > ");
    if (!read_line(fd, name, sizeof name)) return;
    if (name[0] == '\0') strcpy(name, "guest");

    who_add(name);

    char hello[160];
    snprintf(hello, sizeof hello, "\r\n  welcome, \033[1;32m%s\033[0m. welcome back to 1994.", name);
    out_line(fd, hello);

    for (;;) {
        menu(fd);
        if (!read_line(fd, line, sizeof line)) break;
        if (line[0] == '\0') continue;

        char c = line[0];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');

        if (c == 'M') board_read(fd);
        else if (c == 'P') board_post(fd, name);
        else if (c == 'W') {
            FILE *f = fopen(WHO_FILE, "r");
            out_line(fd, "\r\n  --- who's online ---");
            int n = 0;
            if (f) {
                char w[128];
                while (fgets(w, sizeof w, f)) {
                    w[strcspn(w, "\r\n")] = '\0';
                    if (!w[0]) continue;
                    char row[160];
                    snprintf(row, sizeof row, "  * %s", w);
                    out_line(fd, row);
                    n++;
                }
                fclose(f);
            }
            if (n == 0) out_line(fd, "  nobody? that's you, actually.");
        } else if (c == 'G') door_game(fd);
        else if (c == 'Q') { out_line(fd, "\r\n  later. take care.\r\n"); break; }
        else out_line(fd, "  ?  try M, P, W, G or Q.");
    }

    who_remove(name);
}

/* ---------- server ---------- */

int main(int argc, char **argv) {
    int port = DEFAULT_PORT;
    if (argc > 1) port = atoi(argv[1]);
    if (port <= 0 || port > 65535) {
        fprintf(stderr, "usage: %s [port]\n", argv[0]);
        return 1;
    }

    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { perror("socket"); return 1; }

    int yes = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((unsigned short)port);

    if (bind(srv, (struct sockaddr *)&addr, sizeof addr) < 0) { perror("bind"); return 1; }
    if (listen(srv, 16) < 0) { perror("listen"); return 1; }

    printf("bbs listening on port %d — telnet localhost %d\n", port, port);
    fflush(stdout);

    for (;;) {
        struct sockaddr_in cli;
        socklen_t len = sizeof cli;
        int fd = accept(srv, (struct sockaddr *)&cli, &len);
        if (fd < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            break;
        }

        pid_t pid = fork();
        if (pid == 0) {
            close(srv);
            session(fd);
            close(fd);
            _exit(0);
        }
        close(fd);
    }

    close(srv);
    return 0;
}
