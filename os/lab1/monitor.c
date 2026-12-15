#define _POSIX_C_SOURCE 200809L
/* ^^^ Включаем расширения POSIX для pthreads, nanosleep и т.п. */

#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>   /* потоки, мьютексы, условные переменные */
#include <unistd.h>    /* sleep() */


/* ---------- ОПИСАНИЕ СОБЫТИЯ ---------- */
typedef struct {
    int         id;        /* номер события */
    const char *payload;   /* полезная нагрузка (тут просто строка) */
} Event;


/* ---------- ГЛОБАЛЬНОЕ СОСТОЯНИЕ ---------- */
static pthread_mutex_t mtx  = PTHREAD_MUTEX_INITIALIZER;  /* защищает pending и done */
static pthread_cond_t  cond = PTHREAD_COND_INITIALIZER;   /* сигнал "состояние изменилось" */

static Event *pending = NULL;  /* текущее событие "в полёте", которое ждёт потребитель.
                                  NULL => очередь пуста */
static int    done    = 0;     /* флаг: производитель закончил, больше событий не будет */


/* ---------- ПОТОК-ПРОИЗВОДИТЕЛЬ ---------- */
static void *producer(void *arg)
{
    (void)arg;  /* аргумент не используется */

    /* Генерируем 10 событий */
    for (int i = 0; i < 10; ++i) {
        sleep(1);  /* имитируем "работу" — раз в секунду новое событие */

        /* Выделяем память под событие (потребитель её потом освободит) */
        Event *e = malloc(sizeof(*e));
        e->id      = i;
        e->payload = "data";

        pthread_mutex_lock(&mtx);
        /* Ждём, пока потребитель не заберёт предыдущее событие.
           Т.к. pending всего один — это фактически очередь размером 1. */
        while (pending) pthread_cond_wait(&cond, &mtx);

        /* Кладём событие в "слот" и будим потребителя */
        pending = e;
        printf("Producer: event %d sent\n", e->id);
        fflush(stdout);
        pthread_cond_signal(&cond);   /* сигналим — состояние изменилось */
        pthread_mutex_unlock(&mtx);
    }

    /* Все события отправлены — сообщаем потребителю, что мы закончили.
       Перед этим ждём, чтобы последнее событие было обработано. */
    pthread_mutex_lock(&mtx);
    while (pending) pthread_cond_wait(&cond, &mtx);
    done = 1;                          /* ставим флаг "всё, больше не будет" */
    pthread_cond_signal(&cond);        /* будим потребителя, чтобы он увидел done */
    pthread_mutex_unlock(&mtx);
    return NULL;
}


/* ---------- ПОТОК-ПОТРЕБИТЕЛЬ ---------- */
static void *consumer(void *arg)
{
    (void)arg;

    for (;;) {  /* крутимся до флага done */
        pthread_mutex_lock(&mtx);

        /* Ждём, пока появится событие ИЛИ пока производитель не скажет "done".
           Цикл while нужен на случай ложных пробуждений (spurious wakeups). */
        while (!pending && !done) pthread_cond_wait(&cond, &mtx);

        /* Если событий нет и производитель закончил — выходим */
        if (!pending && done) {
            pthread_mutex_unlock(&mtx);
            break;
        }

        /* Забираем событие себе и освобождаем слот */
        Event *e = pending;
        pending  = NULL;
        printf("Consumer: event %d handled\n", e->id);
        fflush(stdout);
        free(e);   /* освобождаем память, выделенную в producer */

        /* Будим производителя — теперь он может положить следующее событие */
        pthread_cond_signal(&cond);
        pthread_mutex_unlock(&mtx);
    }
    return NULL;
}


/* ---------- MAIN ---------- */
int main(void)
{
    pthread_t tp, tc;

    /* Сначала запускаем потребителя, потом производителя —
       но это не принципиально, порядок роли не играет. */
    pthread_create(&tc, NULL, consumer, NULL);
    pthread_create(&tp, NULL, producer,  NULL);

    /* Ждём завершения обоих потоков */
    pthread_join(tp, NULL);
    pthread_join(tc, NULL);

    /* Освобождаем примитивы синхронизации */
    pthread_cond_destroy(&cond);
    pthread_mutex_destroy(&mtx);
    return 0;
}