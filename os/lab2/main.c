#define _POSIX_C_SOURCE 200809L

#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>


static volatile sig_atomic_t sighup_received = 0;

static void on_sighup(int signo)
{
    (void)signo;
   
    sighup_received = 1;
}

int main(void)
{
    int listen_fd, client_fd = -1;

   
    listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd == -1) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    int opt = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(3000);  

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror("bind");
        exit(EXIT_FAILURE);
    }
    if (listen(listen_fd, SOMAXCONN) == -1) {
        perror("listen");
        exit(EXIT_FAILURE);
    }

   
    int flags = fcntl(listen_fd, F_GETFL, 0);
    fcntl(listen_fd, F_SETFL, flags | O_NONBLOCK);

   
    sigset_t block_mask, wait_mask;
    sigemptyset(&block_mask);
    sigaddset(&block_mask, SIGHUP);

   
    if (sigprocmask(SIG_BLOCK, &block_mask, &wait_mask) == -1) {
        perror("sigprocmask");
        exit(EXIT_FAILURE);
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sighup;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;  

    if (sigaction(SIGHUP, &sa, NULL) == -1) {
        perror("sigaction");
        exit(EXIT_FAILURE);
    }

    printf("Сервер запущен. Ожидание соединений...\n");

   
    for (;;) {
       
        if (sighup_received) {
            sighup_received = 0;
            printf("Получен сигнал SIGHUP\n");
           
        }

        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(listen_fd, &readfds);
        int maxfd = listen_fd;

        if (client_fd != -1) {
            FD_SET(client_fd, &readfds);
            if (client_fd > maxfd)
                maxfd = client_fd;
        }

       
        int ready = pselect(maxfd + 1, &readfds, NULL, NULL, NULL, &wait_mask);

        if (ready == -1) {
            if (errno == EINTR) {
               
                continue;
            }
            perror("pselect");
            break;
        }

       
        if (sighup_received) {
            sighup_received = 0;
            printf("Получен сигнал SIGHUP\n");
        }

       
        if (FD_ISSET(listen_fd, &readfds)) {
            for (;;) {
                int new_fd = accept(listen_fd, NULL, NULL);
                if (new_fd == -1) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                        break;     
                    perror("accept");
                    break;
                }

                if (client_fd == -1) {
                   
                    client_fd = new_fd;
                    printf("Принято соединение (fd=%d)\n", client_fd);
                } else {
                   
                    printf("Соединение отклонено: уже есть активный клиент\n");
                    close(new_fd);
                }
            }
        }

       
        if (client_fd != -1 && FD_ISSET(client_fd, &readfds)) {
            char buf[4096];
            ssize_t n = read(client_fd, buf, sizeof(buf));

            if (n > 0) {
                printf("Получено %zd байт от клиента\n", n);
            } else if (n == 0) {
                printf("Клиент закрыл соединение\n");
                close(client_fd);
                client_fd = -1;
            } else {
                if (errno != EINTR) {
                    perror("read");
                    close(client_fd);
                    client_fd = -1;
                }
            }
        }
    }

    if (client_fd != -1)
        close(client_fd);
    close(listen_fd);
    return 0;
}