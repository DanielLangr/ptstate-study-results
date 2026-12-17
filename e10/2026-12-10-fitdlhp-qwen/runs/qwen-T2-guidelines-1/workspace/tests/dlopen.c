/* The shared library loaded with dlopen and unloaded with dlclose: global_fini() before dlclose, as the
 * README requires. The library is used from the main thread and from two pthreads that are joined first.
 * Usage: ./dlopen <path to libtabkit.so>
 */
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

typedef void (*void_fn)(void);
typedef long (*long_fn)(long);

struct api {
  long_fn compute;
};

static void* worker(void* p) {
  struct api* a = (struct api*)p;
  for (long x = 0; x < 100; ++x)
    if (a->compute(x) != 2 * x + 1) {
      fprintf(stderr, "wrong result\n");
      exit(1);
    }
  return NULL;
}

int main(int argc, char** argv) {
  if (argc != 2) return 64;
  void* h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!h) {
    fprintf(stderr, "dlopen: %s\n", dlerror());
    return 1;
  }
  void_fn gi = (void_fn)dlsym(h, "tabkit_global_init");
  void_fn gf = (void_fn)dlsym(h, "tabkit_global_fini");
  long_fn compute = (long_fn)dlsym(h, "tabkit_compute");
  if (!gi || !gf || !compute) return 1;

  gi();
  for (long x = 0; x < 100; ++x)
    if (compute(x) != 2 * x + 1) return 1;

  struct api a = {compute};
  pthread_t t1, t2;
  pthread_create(&t1, NULL, worker, &a);
  pthread_create(&t2, NULL, worker, &a);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);

  gf();  // before dlclose
  dlclose(h);
  printf("dlopen: ok\n");
  return 0;
}
