#ifndef COMMON_H
#define COMMON_H
#include <amqp.h>
#include <amqp_tcp_socket.h>

#define TASKS_QUEUE   "tasks"
#define RESULTS_QUEUE "results"

amqp_connection_state_t mq_connect(void);
void mq_publish(amqp_connection_state_t c, const char *queue, const char *body);
void die(const char *msg);
#endif
