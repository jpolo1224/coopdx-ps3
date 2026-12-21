#pragma once
/* The few pthread calls libjuice makes, on lv2 threads and mutexes. A statically initialised
 * mutex (PTHREAD_MUTEX_INITIALIZER) is created on first lock. */
#include <stdint.h>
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
typedef struct { int unused; } pthread_attr_t;

typedef struct { int unused; } pthread_cond_t;
typedef struct { int unused; } pthread_condattr_t;

#define PTHREAD_MUTEX_NORMAL 0
#define PTHREAD_MUTEX_RECURSIVE 1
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

#ifdef __cplusplus
}
#endif
