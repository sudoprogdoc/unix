#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <poll.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include "common.h"

#define MAX_JOBS    100
#define MAX_PARTS   1000
#define MAX_WORKERS 32

struct job {
    unsigned long id, from, to, primes;
    int parts, done, nworkers;
    char seen[MAX_PARTS];   /* защита от повторной доставки */
    struct { char name[64]; int parts; } workers[MAX_WORKERS];
};

static struct job jobs[MAX_JOBS];   /* кольцевой буфер в памяти */
static unsigned long next_id;

static void handle_result(const char *body) {
    unsigned long id, count;
    int part, i;
    char name[64];
    if (sscanf(body, "%lu %d %lu %63s", &id, &part, &count, name) != 4) return;
    struct job *j = &jobs[id % MAX_JOBS];
    if (j->id != id || part < 0 || part >= j->parts || j->seen[part]) return;
    j->seen[part] = 1;
    j->done++;
    j->primes += count;
    for (i = 0; i < j->nworkers && strcmp(j->workers[i].name, name); i++) ;
    if (i == MAX_WORKERS) return;
    if (i == j->nworkers) { strcpy(j->workers[i].name, name); j->nworkers++; }
    j->workers[i].parts++;
}

static void drain_results(amqp_connection_state_t c) {
    for (;;) {
        amqp_envelope_t e;
        struct timeval zero = {0, 0};
        amqp_maybe_release_buffers(c);
        amqp_rpc_reply_t r = amqp_consume_message(c, &e, &zero, 0);
        if (r.reply_type == AMQP_RESPONSE_LIBRARY_EXCEPTION &&
            r.library_error == AMQP_STATUS_TIMEOUT) return;
        if (r.reply_type != AMQP_RESPONSE_NORMAL) die("consume_message");
        char body[192] = {0};
        size_t len = e.message.body.len < sizeof body - 1 ? e.message.body.len : sizeof body - 1;
        memcpy(body, e.message.body.bytes, len);
        handle_result(body);
        amqp_basic_ack(c, 1, e.delivery_tag, 0);
        amqp_destroy_envelope(&e);
    }
}

static void reply(int fd, const char *status, const char *json) {
    char head[256];
    int n = snprintf(head, sizeof head,
        "HTTP/1.1 %s\r\nContent-Type: application/json\r\n"
        "Content-Length: %zu\r\nConnection: close\r\n\r\n", status, strlen(json));
    send(fd, head, n, 0);
    send(fd, json, strlen(json), 0);
}

static void create_job(int fd, amqp_connection_state_t c, const char *query) {
    unsigned long from, to;
    int parts;
    if (sscanf(query, "from=%lu&to=%lu&parts=%d", &from, &to, &parts) != 3 ||
        from > to || to > 1000000000UL || parts < 1 || parts > MAX_PARTS ||
        (unsigned long)parts > to - from + 1) {
        reply(fd, "400 Bad Request", "{\"error\":\"need from<=to<=1e9, 1<=parts<=1000\"}\n");
        return;
    }
    unsigned long id = next_id++;
    struct job *j = &jobs[id % MAX_JOBS];
    memset(j, 0, sizeof *j);
    j->id = id; j->from = from; j->to = to; j->parts = parts;

    unsigned long total = to - from + 1, start = from;
    for (int i = 0; i < parts; i++) {
        unsigned long size = total / parts + ((unsigned long)i < total % parts);
        char msg[128];
        snprintf(msg, sizeof msg, "%lu %d %lu %lu", id, i, start, start + size - 1);
        mq_publish(c, TASKS_QUEUE, msg);
        start += size;
    }
    char json[64];
    snprintf(json, sizeof json, "{\"job_id\":%lu}\n", id);
    reply(fd, "202 Accepted", json);
}

static void show_job(int fd, unsigned long id) {
    struct job *j = &jobs[id % MAX_JOBS];
    if (!id || j->id != id) { reply(fd, "404 Not Found", "{\"error\":\"no such job\"}\n"); return; }
    char json[4096];
    int n = snprintf(json, sizeof json,
        "{\"job_id\":%lu,\"status\":\"%s\",\"from\":%lu,\"to\":%lu,"
        "\"done\":%d,\"parts\":%d,\"primes\":%lu,\"workers\":{",
        id, j->done == j->parts ? "done" : "running", j->from, j->to,
        j->done, j->parts, j->primes);
    for (int i = 0; i < j->nworkers; i++)
        n += snprintf(json + n, sizeof json - n, "%s\"%s\":%d",
                      i ? "," : "", j->workers[i].name, j->workers[i].parts);
    snprintf(json + n, sizeof json - n, "}}\n");
    reply(fd, "200 OK", json);
}

static void handle_http(int fd, amqp_connection_state_t c) {
    struct timeval tv = {2, 0};     /* медленный клиент не повесит сервис */
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char req[2048] = {0};
    size_t len = 0;
    while (len < sizeof req - 1 && !strstr(req, "\r\n\r\n")) {
        ssize_t n = recv(fd, req + len, sizeof req - 1 - len, 0);
        if (n <= 0) return;
        len += n;
    }
    unsigned long id;
    if (!strncmp(req, "POST /jobs?", 11)) create_job(fd, c, req + 11);
    else if (sscanf(req, "GET /jobs/%lu", &id) == 1) show_job(fd, id);
    else reply(fd, "404 Not Found", "{\"error\":\"unknown route\"}\n");
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    next_id = (unsigned long)time(NULL);   /* старые результаты не совпадут с новыми id */

    amqp_connection_state_t c = mq_connect();
    amqp_basic_consume(c, 1, amqp_cstring_bytes(RESULTS_QUEUE), amqp_empty_bytes,
                       0, 0, 0, amqp_empty_table);
    if (amqp_get_rpc_reply(c).reply_type != AMQP_RESPONSE_NORMAL) die("consume");

    int srv = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(8080)};
    if (bind(srv, (struct sockaddr *)&a, sizeof a) || listen(srv, 64)) die("bind/listen");
    puts("manager listening on :8080");
    fflush(stdout);

    /* один поток: соединение librabbitmq не потокобезопасно */
    for (;;) {
        struct pollfd p[2] = {{srv, POLLIN, 0}, {amqp_get_sockfd(c), POLLIN, 0}};
        poll(p, 2, 100);
        drain_results(c);
        if (p[0].revents & POLLIN) {
            int fd = accept(srv, NULL, NULL);
            if (fd >= 0) { handle_http(fd, c); close(fd); }
        }
    }
}
