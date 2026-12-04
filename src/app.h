#ifndef APP_H
#define APP_H

#include <semaphore.h>
#include <signal.h>
#include "queue.h"

#define SEM_ATEND_NAME "/sem_atend"
#define SEM_BLOCK_NAME "/sem_block"

typedef struct {
    int n; // numero de clientes a criar. 0 = infinito
    long x; // paciencia maxima
    queue_t q;  
    sem_t *sem_atend;
    sem_t *sem_block;
    int created;
    int attended;
    int satisfied;

    //sinais entre threads
    volatile sig_atomic_t parar; // tecla 's' ou sinal de encerramento
    volatile sig_atomic_t recepcao_concluida; // recepcao terminou
    volatile sig_atomic_t fatal; // erro irrecuperavel (ex.: ./cliente ausente)
} app_t;

#endif
