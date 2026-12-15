#define _POSIX_C_SOURCE 200809L


#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>  
#include <unistd.h>   



typedef struct {
    int         id;       
    const char *payload;  
} Event;



static pthread_mutex_t mtx  = PTHREAD_MUTEX_INITIALIZER; 
static pthread_cond_t  cond = PTHREAD_COND_INITIALIZER;  

static Event *pending = NULL; 
static int    done    = 0;    



static void *producer(void *arg)
{
    (void)arg; 

   
    for (int i = 0; i < 10; ++i) {
        sleep(1); 

       
        Event *e = malloc(sizeof(*e));
        e->id      = i;
        e->payload = "data";

        pthread_mutex_lock(&mtx);
       
        while (pending) pthread_cond_wait(&cond, &mtx);

       
        pending = e;
        printf("Producer: event %d sent\n", e->id);
        fflush(stdout);
        pthread_cond_signal(&cond);  
        pthread_mutex_unlock(&mtx);
    }

   
    pthread_mutex_lock(&mtx);
    while (pending) pthread_cond_wait(&cond, &mtx);
    done = 1;                         
    pthread_cond_signal(&cond);       
    pthread_mutex_unlock(&mtx);
    return NULL;
}



static void *consumer(void *arg)
{
    (void)arg;

    for (;;) { 
        pthread_mutex_lock(&mtx);

       
        while (!pending && !done) pthread_cond_wait(&cond, &mtx);

       
        if (!pending && done) {
            pthread_mutex_unlock(&mtx);
            break;
        }

       
        Event *e = pending;
        pending  = NULL;
        printf("Consumer: event %d handled\n", e->id);
        fflush(stdout);
        free(e);  

       
        pthread_cond_signal(&cond);
        pthread_mutex_unlock(&mtx);
    }
    return NULL;
}



int main(void)
{
    pthread_t tp, tc;

   
    pthread_create(&tc, NULL, consumer, NULL);
    pthread_create(&tp, NULL, producer,  NULL);

   
    pthread_join(tp, NULL);
    pthread_join(tc, NULL);

   
    pthread_cond_destroy(&cond);
    pthread_mutex_destroy(&mtx);
    return 0;
}