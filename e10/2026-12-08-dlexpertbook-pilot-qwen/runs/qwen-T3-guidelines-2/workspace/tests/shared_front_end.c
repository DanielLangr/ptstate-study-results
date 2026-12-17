/* A front end built separately: it links libengine.so and uses only its C interface, from POSIX
 * threads. It must print sum=1000000 and leave no state and no table when the process ends (T3). */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>

long engine_evaluate(long x);
void engine_host_thread_begin(void);
void engine_host_thread_end(void);
void engine_host_main_end(void);
long xlib_diag_states_alive(void);
long xlib_diag_tables_alive(void);
long xlib_diag_bad_uses(void);

#define ITEMS 1000
#define WORKERS 4

static long partial[WORKERS];

static void *worker(void *arg) {
  long w = (long)(intptr_t)arg;
  long size = (ITEMS + WORKERS - 1) / WORKERS;
  long lo = w * size, hi = lo + size;
  if (hi > ITEMS) hi = ITEMS;
  engine_host_thread_begin();
  long p = 0;
  for (long x = lo; x < hi; ++x) p += engine_evaluate(x);
  engine_host_thread_end();
  partial[w] = p;
  return 0;
}

int main(void) {
  pthread_t t[WORKERS];
  for (long w = 0; w < WORKERS; ++w) pthread_create(&t[w], 0, worker, (void *)(intptr_t)w);
  long sum = 0;
  for (long w = 0; w < WORKERS; ++w) {
    pthread_join(t[w], 0);
    sum += partial[w];
  }
  engine_host_main_end();
  printf("sum=%ld\n", sum);
  if (sum != ITEMS * ITEMS || xlib_diag_states_alive() != 0 || xlib_diag_tables_alive() != 0 ||
      xlib_diag_bad_uses() != 0) {
    fprintf(stderr, "shared_front_end: states %ld, tables %ld, bad uses %ld\n",
            xlib_diag_states_alive(), xlib_diag_tables_alive(), xlib_diag_bad_uses());
    return 1;
  }
  return 0;
}
