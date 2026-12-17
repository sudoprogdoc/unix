#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "common.h"

void die(const char *msg) {
    fprintf(stderr, "fatal: %s\n", msg);
    exit(1);               /* Docker перезапустит контейнер */
}

static const char *env_or(const char *name, const char *def) {
    const char *v = getenv(name);
    return v ? v : def;
}

static void declare(amqp_connection_state_t c, const char *q) {
    /* durable-очередь переживает перезапуск брокера */
    amqp_queue_declare(c, 1, amqp_cstring_bytes(q), 0, 1, 0, 0, amqp_empty_table);
    if (amqp_get_rpc_reply(c).reply_type != AMQP_RESPONSE_NORMAL) die("queue.declare");
}

amqp_connection_state_t mq_connect(void) {
    const char *host = env_or("RABBITMQ_HOST", "rabbitmq");
    for (int attempt = 0; attempt < 30; attempt++, sleep(2)) {
        amqp_connection_state_t c = amqp_new_connection();
        amqp_socket_t *s = amqp_tcp_socket_new(c);
        if (s && amqp_socket_open(s, host, 5672) == AMQP_STATUS_OK) {
            /* heartbeat = 0: долгий расчёт не разорвёт соединение */
            amqp_rpc_reply_t r = amqp_login(c, "/", 0, 131072, 0, AMQP_SASL_METHOD_PLAIN,
                env_or("RABBITMQ_USER", "guest"), env_or("RABBITMQ_PASS", "guest"));
            if (r.reply_type != AMQP_RESPONSE_NORMAL) die("login");
            amqp_channel_open(c, 1);
            if (amqp_get_rpc_reply(c).reply_type != AMQP_RESPONSE_NORMAL) die("channel.open");
            declare(c, TASKS_QUEUE);
            declare(c, RESULTS_QUEUE);
            return c;
        }
        amqp_destroy_connection(c);
        fprintf(stderr, "waiting for RabbitMQ at %s...\n", host);
    }
    die("RabbitMQ unavailable");
    return NULL;
}

void mq_publish(amqp_connection_state_t c, const char *queue, const char *body) {
    amqp_basic_properties_t p;
    p._flags = AMQP_BASIC_DELIVERY_MODE_FLAG;
    p.delivery_mode = 2;   /* persistent */
    if (amqp_basic_publish(c, 1, amqp_empty_bytes, amqp_cstring_bytes(queue), 0, 0,
                           &p, amqp_cstring_bytes(body)) != AMQP_STATUS_OK)
        die("publish");
}
