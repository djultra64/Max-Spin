/* Native Windows guest scheduling contract. Own work: djultra64.
 * A registered guest must get CPU time while a peer computes, but a generated
 * loop backedge is not a request to switch to the other guest every time. */
#include "guest_turn_windows.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); ExitProcess(1); } } while (0)

static volatile LONG inside, started, finished, loops, ready;
enum { ITERATIONS = 60000 };

static DWORD WINAPI peer(LPVOID ignored)
{
    (void)ignored;
    InterlockedExchange(&ready, 1);
    guest_turn_join();
    InterlockedExchange(&started, 1);
    do {
        CHECK(InterlockedIncrement(&inside) == 1);
        InterlockedIncrement(&loops);
        InterlockedDecrement(&inside);
        guest_turn_checkpoint();
    } while (!InterlockedCompareExchange(&finished, 0, 0));
    return 0;
}

int main(void)
{
    uint64_t before, after, kicks, queued;
    guest_turn_join();
    guest_turn_counts(&before, &kicks);
    HANDLE worker = CreateThread(NULL, 0, peer, NULL, 0, NULL);
    CHECK(worker);
    ULONGLONG start = GetTickCount64();
    do {
        CHECK(GetTickCount64() - start < 5000);
        guest_turn_counts(NULL, &queued);
    } while (!ready || queued == kicks);
    CHECK(!started);
    /* No blocking call or explicit yield. The contender must still progress. */
    while (!started) {
        CHECK(GetTickCount64() - start < 5000);
        guest_turn_checkpoint();
    }
    for (int i = 0; i < ITERATIONS; i++) {
        CHECK(InterlockedIncrement(&inside) == 1);
        InterlockedDecrement(&inside);
        guest_turn_checkpoint();
    }
    InterlockedExchange(&finished, 1);
    CHECK(WaitForSingleObject(worker, 5000) == WAIT_OBJECT_0);
    CloseHandle(worker);
    guest_turn_counts(&after, NULL);
    printf("Windows turns: %llu handoffs on %u checkpoints, peer=%ld, elapsed=%llu ms\n",
           (unsigned long long)(after - before), (unsigned)ITERATIONS, loops,
           (unsigned long long)(GetTickCount64() - start));
    CHECK(loops && after > before);
    /* Count actual handoffs, never make wall-clock throughput a CI gate. */
    CHECK(after - before < ITERATIONS / 8);
    return 0;
}
