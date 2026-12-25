// A long line between two programs on this machine, for measure.py: UDP to 127.0.0.1:45003 goes on to [::1]:45002, and
// answers go back to whoever sent last. Every packet waits, in both directions, and none overtakes another. One side has
// IPv4 only and the other IPv6 only, because iroh looks for shorter paths by itself and would find the one past this.
//
//     cc -O2 -o target/line pkg/iroh/speed/line.c
//     target/line DELAY_MS [BYTES_A_SECOND QUEUE_BYTES]
//
// With the last two, packets leave one after the other at that speed, each direction by itself. What finds more than
// QUEUE_BYTES waiting before it is dropped, as a router does. On SIGTERM it says what it passed on and dropped. "no room"
// is this program's own fault: such a run counts for nothing.
// It never sleeps while a packet is under way, so it needs a processor of its own.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define ROOM (64u << 20)
#define MANY (1u << 17)
#define LONGEST 9216u

typedef struct { uint64_t due; uint32_t at, len; } packet;
typedef struct {
    const char *name;
    uint8_t *bytes;
    packet *packets;
    uint64_t first, next; // Of packets, counted from the start; their place is that modulo MANY.
    uint32_t end;         // Where the next one's bytes go.
    uint64_t free_at, passed, passed_bytes, queue_full, no_room, most_waiting;
} way;

static uint64_t delay, rate, queue;
static volatile sig_atomic_t over;

static void stop(int s) { (void)s; over = 1; }

static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

// Room for one packet at w->end, or not.
static int has_room(way *w) {
    if (w->next - w->first == MANY) return 0;
    if (w->next == w->first) { w->end = 0; return 1; }
    uint32_t begin = w->packets[w->first % MANY].at;
    if (w->end >= begin) {
        if (ROOM - w->end >= LONGEST) return 1;
        if (begin <= LONGEST) return 0;
        w->end = 0;
        return 1;
    }
    return begin - w->end > LONGEST;
}

static void take_in(way *w, int fd, struct sockaddr *from, socklen_t from_size) {
    static uint8_t lost[LONGEST];
    for (int i = 0; i < 64; i++) {
        int room = has_room(w);
        uint8_t *to = room ? w->bytes + w->end : lost;
        socklen_t size = from_size;
        ssize_t n = recvfrom(fd, to, LONGEST, 0, from, &size);
        if (n < 0) return; // Nothing there, or the other side has no socket yet.
        if (!room) { w->no_room++; continue; }
        uint64_t now = now_ns();
        if (w->free_at < now) w->free_at = now;
        if (rate) {
            uint64_t waiting = (w->free_at - now) * rate / 1000000000u;
            if (waiting + (uint64_t)n > queue) { w->queue_full++; continue; }
            if (waiting > w->most_waiting) w->most_waiting = waiting;
            w->free_at += (uint64_t)n * 1000000000u / rate;
        }
        w->packets[w->next % MANY] = (packet){w->free_at + delay, w->end, (uint32_t)n};
        w->next++;
        w->end += (uint32_t)n;
    }
}

static void pass_on(way *w, int fd, const struct sockaddr *to, socklen_t to_size) {
    uint64_t now = now_ns();
    while (w->first != w->next && w->packets[w->first % MANY].due <= now) {
        packet *p = &w->packets[w->first % MANY];
        ssize_t n = sendto(fd, w->bytes + p->at, p->len, 0, to, to_size);
        if (n < 0 && (errno == EAGAIN || errno == ENOBUFS)) return; // Its turn comes again.
        w->passed++;
        w->passed_bytes += p->len;
        w->first++;
    }
}

static int udp(const struct sockaddr *at, socklen_t at_size) {
    int fd = socket(at->sa_family, SOCK_DGRAM, 0), size = 7 << 20;
    if (fd < 0 || bind(fd, at, at_size) != 0) { perror("a socket"); exit(1); }
    // Smaller where the system allows no more.
    while (setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof size) != 0 && size > 65536) size /= 2;
    int out = size;
    while (setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &out, sizeof out) != 0 && out > 65536) out /= 2;
    fcntl(fd, F_SETFL, O_NONBLOCK);
    return fd;
}

static void say(const way *w) {
    printf("%s: %llu packets, %llu bytes, dropped %llu queue full, %llu no room, at most %llu bytes waited\n", w->name, (unsigned long long)w->passed,
           (unsigned long long)w->passed_bytes, (unsigned long long)w->queue_full, (unsigned long long)w->no_room, (unsigned long long)w->most_waiting);
}

int main(int argc, char **argv) {
    if (argc != 2 && argc != 4) { fprintf(stderr, "line DELAY_MS [BYTES_A_SECOND QUEUE_BYTES]\n"); return 2; }
    delay = strtoull(argv[1], NULL, 10) * 1000000u;
    if (argc == 4) { rate = strtoull(argv[2], NULL, 10); queue = strtoull(argv[3], NULL, 10); }
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    struct sockaddr_in here = {.sin_family = AF_INET, .sin_port = htons(45003), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)}, caller = {0};
    struct sockaddr_in6 there = {.sin6_family = AF_INET6, .sin6_addr = IN6ADDR_LOOPBACK_INIT}, from;
    int near = udp((struct sockaddr *)&here, sizeof here), far = udp((struct sockaddr *)&there, sizeof there);
    there.sin6_port = htons(45002);
    way ways[2] = {{.name = "there"}, {.name = "back"}};
    for (int i = 0; i < 2; i++) {
        ways[i].bytes = malloc(ROOM);
        ways[i].packets = malloc(MANY * sizeof(packet));
        if (!ways[i].bytes || !ways[i].packets) return 1;
    }
    while (!over) {
        if (ways[0].first == ways[0].next && ways[1].first == ways[1].next) {
            struct pollfd both[2] = {{.fd = near, .events = POLLIN}, {.fd = far, .events = POLLIN}};
            poll(both, 2, 1000);
        }
        take_in(&ways[0], near, (struct sockaddr *)&caller, sizeof caller);
        take_in(&ways[1], far, (struct sockaddr *)&from, sizeof from);
        pass_on(&ways[0], far, (struct sockaddr *)&there, sizeof there);
        if (caller.sin_port) pass_on(&ways[1], near, (struct sockaddr *)&caller, sizeof caller);
    }
    say(&ways[0]);
    say(&ways[1]);
    return 0;
}
