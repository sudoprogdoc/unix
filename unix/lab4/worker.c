#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "common.h"

static int is_prime(unsigned long n) {
    if (n < 4) return n > 1;
    if (n % 2 == 0 || n % 3 == 0) return 0;
    for (unsigned long d = 5; d * d <= n; d += 6)
        if (n % d == 0 || n % (d + 2) == 0) return 0;
    return 1;
}

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    char host[64] = "worker";
    gethostname(host, sizeof host - 1);   /* в Docker это ID контейнера */

    amqp_connection_state_t c = mq_connect();
    amqp_basic_qos(c, 1, 0, 1, 0);        /* не более 1 задачи на работника */
    amqp_basic_consume(c, 1, amqp_cstring_bytes(TASKS_QUEUE), amqp_empty_bytes,
                       0, 0 /* ручной ack */, 0, amqp_empty_table);
    if (amqp_get_rpc_reply(c).reply_type != AMQP_RESPONSE_NORMAL) die("consume");
    printf("worker %s ready\n", host);

    for (;;) {
        amqp_envelope_t e;
        amqp_maybe_release_buffers(c);
        if (amqp_consume_message(c, &e, NULL, 0).reply_type != AMQP_RESPONSE_NORMAL)
            die("consume_message");

        char body[128] = {0};
        size_t len = e.message.body.len < sizeof body - 1 ? e.message.body.len : sizeof body - 1;
        memcpy(body, e.message.body.bytes, len);

        unsigned long job, from, to, count = 0;
        int part;
        if (sscanf(body, "%lu %d %lu %lu", &job, &part, &from, &to) == 4) {
            for (unsigned long n = from; n <= to; n++) count += is_prime(n);
            char out[192];
            snprintf(out, sizeof out, "%lu %d %lu %s", job, part, count, host);
            mq_publish(c, RESULTS_QUEUE, out);
            printf("job %lu part %d [%lu..%lu] -> %lu\n", job, part, from, to, count);
        }
        /* ack только после отправки результата: упавший работник не теряет задачу */
        amqp_basic_ack(c, 1, e.delivery_tag, 0);
        amqp_destroy_envelope(&e);
    }
}
