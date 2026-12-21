#pragma once
/* The few pthread calls libjuice makes, on lv2 threads and mutexes. A statically initialised
 * mutex (PTHREAD_MUTEX_INITIALIZER) is created on first lock. */
#include <stdint.h>
#include <stddef.h>
#include <sys/thread.h>
#include <sys/mutex.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	volatile uint32_t state; /* 0 = not created, 1 = being created, 2 = ready */
	int type;
	sys_mutex_t id;
} pthread_mutex_t;
typedef struct { int type; } pthread_mutexattr_t;
typedef struct ps3_pthread *pthread_t;
typedef struct { int detached; size_t stack; } pthread_attr_t;

typedef struct { int unused; } pthread_cond_t;
typedef struct { int unused; } pthread_condattr_t;

#define PTHREAD_MUTEX_NORMAL 0
#define PTHREAD_MUTEX_RECURSIVE 1
#define PTHREAD_MUTEX_ERRORCHECK PTHREAD_MUTEX_NORMAL
#define PTHREAD_CREATE_JOINABLE 0
#define PTHREAD_CREATE_DETACHED 1
#define PTHREAD_MUTEX_DEFAULT PTHREAD_MUTEX_NORMAL
#define PTHREAD_MUTEX_INITIALIZER { 0, PTHREAD_MUTEX_RECURSIVE, 0 }

int pthread_mutexattr_init(pthread_mutexattr_t *a);
int pthread_mutexattr_settype(pthread_mutexattr_t *a, int type);
int pthread_mutexattr_destroy(pthread_mutexattr_t *a);
int pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *a);
int pthread_mutex_lock(pthread_mutex_t *m);
int pthread_mutex_unlock(pthread_mutex_t *m);
int pthread_mutex_destroy(pthread_mutex_t *m);
int pthread_create(pthread_t *t, const pthread_attr_t *attr, void *(*fn)(void *), void *arg);
int pthread_join(pthread_t t, void **ret);
int pthread_detach(pthread_t t);
void pthread_exit(void *ret) __attribute__((noreturn));
int pthread_cancel(pthread_t t); /* not possible on lv2: always fails */
int pthread_mutex_trylock(pthread_mutex_t *m);
int pthread_attr_init(pthread_attr_t *a);
int pthread_attr_destroy(pthread_attr_t *a);
int pthread_attr_setdetachstate(pthread_attr_t *a, int state);
int pthread_attr_setstack(pthread_attr_t *a, void *stack, size_t size);
int pthread_attr_setstacksize(pthread_attr_t *a, size_t size);

#ifdef __cplusplus
}
#endif
