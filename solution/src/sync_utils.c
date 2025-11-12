#define _XOPEN_SOURCE 700
#include <unistd.h>
#include "sync_utils.h"
#include <sys/time.h>
#include <string.h>

int usleep(unsigned int usec);
uint64_t now_ms(void) {
  struct timeval tv; gettimeofday(&tv, NULL);
  return (uint64_t)tv.tv_sec * 1000ULL + tv.tv_usec / 1000ULL;
}

pthread_t spawn(thread_fn fn, void *arg, const char *name) {
  (void)name; /* name useful for extended logging */
  pthread_t t;
  if (pthread_create(&t, NULL, fn, arg)) DIE("pthread_create");
  return t;
}
void join(pthread_t t) { if (pthread_join(t, NULL)) DIE("pthread_join"); }

void jitter_us(int min_us, int max_us) {
  int span = (max_us > min_us) ? (max_us - min_us) : 1;
  int d = min_us + (rand() % span);
  usleep(d);
}

/* ------- Reader-Writer Lock: initialization and cleanup ------- */
int rw_init(rwlock_t *rw) {
  if (!rw) return -1;
  if (pthread_mutex_init(&rw->m, NULL)) return -1;
  if (sem_init(&rw->wlock, 0, 0)) {
    pthread_mutex_destroy(&rw->m);
    return -1;
  }
  rw->readers = 0;
  rw->writers_waiting = 0;
  rw->writer_active = false;
  return 0;
}

void rw_destroy(rwlock_t *rw) {
  if (!rw) return;
  pthread_mutex_destroy(&rw->m);
  sem_destroy(&rw->wlock);
}
/* RW lock functions are implemented in readers_writers.c */

/* ------- Food Tray Helper Functions ------- */
food_tray_t* create_food_tray(int tray_id, const char *food_name, int cook_id) {
  food_tray_t *tray = malloc(sizeof(food_tray_t));
  if (!tray) DIE("malloc food_tray");
  
  tray->tray_id = tray_id;
  tray->food_name = strdup(food_name);
  if (!tray->food_name) DIE("strdup food_name");
  tray->prepared_by = cook_id;
  
  return tray;
}

void free_food_tray(food_tray_t *tray) {
  if (tray) {
    free(tray->food_name);
    free(tray);
  }
}

/* ------- Bounded Buffer: initialization and operations ------- */
int bb_init(bb_t *q, int capacity) {
  if (!q || capacity <= 0) return -1;
  q->buf = calloc((size_t)capacity, sizeof(food_tray_t*));
  if (!q->buf) return -1;
  q->cap = capacity;
  q->head = 0;
  q->tail = 0;
  if (pthread_mutex_init(&q->m, NULL)) {
    free(q->buf);
    return -1;
  }
  if (sem_init(&q->empty, 0, (unsigned)capacity)) {
    pthread_mutex_destroy(&q->m);
    free(q->buf);
    return -1;
  }
  if (sem_init(&q->full, 0, 0)) {
    sem_destroy(&q->empty);
    pthread_mutex_destroy(&q->m);
    free(q->buf);
    return -1;
  }
  return 0;
}

void bb_destroy(bb_t *q) {
  if (!q) return;
  pthread_mutex_destroy(&q->m);
  sem_destroy(&q->empty);
  sem_destroy(&q->full);
  free(q->buf);
  q->buf = NULL;
}

void bb_put(bb_t *q, food_tray_t *tray) {
  if (!q || !tray) return;
  sem_wait(&q->empty);
  pthread_mutex_lock(&q->m);
  q->buf[q->tail] = tray;
  q->tail = (q->tail + 1) % q->cap;
  pthread_mutex_unlock(&q->m);
  sem_post(&q->full);
}

food_tray_t* bb_take(bb_t *q) {
  if (!q) return NULL;
  sem_wait(&q->full);
  pthread_mutex_lock(&q->m);
  food_tray_t *tray = q->buf[q->head];
  q->buf[q->head] = NULL;
  q->head = (q->head + 1) % q->cap;
  pthread_mutex_unlock(&q->m);
  sem_post(&q->empty);
  return tray;
}
