"""Wait for a thread that closes its own handle. Own work: djultra64.

Career's tournament script thread closes its handle and exits while the main
thread waits for it. The wait must keep the object alive until it has returned.
"""
import os
from pathlib import Path
import shutil
import subprocess

import pytest


COMPAT = Path(__file__).resolve().parents[1] / 'vendor/xboxrecomp/src/platform/win32_compat.c'


def test_a_wait_keeps_the_thread_object(tmp_path):
    compiler = shutil.which(os.environ.get('CC', 'clang' if os.name == 'nt' else 'cc'))
    if not compiler:
        pytest.skip('C compiler required')
    source = COMPAT.read_text(encoding='utf-8')

    def function(start):
        start = source.rindex('\n' + start) + 1     # past any declaration
        return source[start:source.index('\n}\n', start) + 3]

    record = source[source.index('typedef enum { K_EVENT'):
                    source.index('/* Multi-object waits share')]
    functions = ''.join(map(function, (
        'static w32_object *obj_alloc(', 'static void obj_release(', 'BOOL CloseHandle(',
        'static void deadline_from_ms(', 'static int timespec_before(',
        'static int waitable_due(', 'static DWORD wait_single_precise(',
        'VOID ExitThread(')))

    unit = tmp_path / 'thread_wait.c'
    unit.write_text(r'''
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
typedef int BOOL;
typedef int32_t LONG;
typedef uint32_t DWORD;
typedef size_t SIZE_T;
typedef uintptr_t ULONG_PTR;
typedef void VOID, *HANDLE, *PVOID, *LPVOID;
typedef DWORD (*LPTHREAD_START_ROUTINE)(LPVOID);
typedef VOID (*PAPCFUNC)(ULONG_PTR);
typedef VOID (*WAITORTIMERCALLBACK)(PVOID, unsigned char);
#define TRUE 1
#define INFINITE 0xFFFFFFFFu
#define WAIT_OBJECT_0 0u
#define WAIT_TIMEOUT 258u
#define WAIT_FAILED 0xFFFFFFFFu
#define ERROR_GEN_FAILURE 31
#define W32_EVENT_CLOCKWAIT 0
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define PSEUDO_CURRENT_PROCESS ((HANDLE)(intptr_t)-1)
#define PSEUDO_CURRENT_THREAD ((HANDLE)(intptr_t)-2)
#define InterlockedIncrement(p) __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST)
#define InterlockedDecrement(p) __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST)
#define CloseHandle compat_CloseHandle      /* real names on Windows */
#define ExitThread compat_ExitThread
#define SetLastError(e) ((void)(e))
#define w32_sched_observer_host_done(a, b, c) ((void)(a), (void)(b), (void)(c))
#define w32_sched_observer_turn_begin() ((void)0)
#define w32_sched_observer_turn_end() ((void)0)
static void multiwait_notify(void) {}
static DWORD GetCurrentThreadId(void) { return 1; }

/* The guest CPU is one lock. A thread gives it up before it sleeps. */
static pthread_mutex_t turn = PTHREAD_MUTEX_INITIALIZER;
static int gc_block(void) { pthread_mutex_unlock(&turn); return 1; }
static void gc_unblock(int blocked) { if (blocked) pthread_mutex_lock(&turn); }

/* Hold the waiter back after its wake-up, so that the other thread is gone
 * before the waiter looks at the object again. */
static pthread_t waiter;
static int waiter_done, frees, early;
static int slow_wait(pthread_cond_t *c, pthread_mutex_t *m) {
    int rc = pthread_cond_wait(c, m);
    usleep(200000);
    return rc;
}
static int note_unlock(pthread_mutex_t *m) {
    if (pthread_equal(pthread_self(), waiter))
        __atomic_store_n(&waiter_done, 1, __ATOMIC_SEQ_CST);
    return pthread_mutex_unlock(m);
}
static void note_free(void *p) {
    if (!p) return;                 /* the paths of other kinds */
    if (!__atomic_load_n(&waiter_done, __ATOMIC_SEQ_CST)) early = 1;
    __atomic_add_fetch(&frees, 1, __ATOMIC_SEQ_CST);
}
#define pthread_cond_wait slow_wait
#define pthread_mutex_unlock note_unlock
#define free note_free
''' + record + 'static __thread w32_object *t_self_obj;\n' + functions + r'''
#undef pthread_mutex_unlock
static void *script(void *object) {
    t_self_obj = object;
    pthread_mutex_lock(&turn);      /* free only once the waiter sleeps */
    CloseHandle(object);
    ExitThread(7);
    return NULL;
}
int main(void) {
    pthread_t thread;
    w32_object *o = obj_alloc(K_THREAD);
    o->refcount = 2;                /* the handle and the thread itself */
    waiter = pthread_self();
    pthread_mutex_lock(&turn);
    if (pthread_create(&thread, NULL, script, o)) return 2;
    DWORD result = wait_single_precise(o, INFINITE, NULL);
    pthread_join(thread, NULL);
    printf("result=%u frees=%d early=%d\n", result, frees, early);
    return result != WAIT_OBJECT_0 || frees != 1 || early;
}
''', encoding='utf-8')
    binary = tmp_path / ('wait.exe' if os.name == 'nt' else 'wait')
    command = [compiler, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-pthread', unit, '-o', binary]
    if os.name == 'nt':
        command.append('-static')
    subprocess.run(command, check=True)
    done = subprocess.run([binary], capture_output=True, text=True, timeout=60)
    assert done.returncode == 0, done.stdout + done.stderr
