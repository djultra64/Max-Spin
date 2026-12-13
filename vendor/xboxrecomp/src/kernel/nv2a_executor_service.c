/* One optional render service on the idle boundary. Own work: djultra64. */
#include "nv2a_executor_service.h"
#include <stdatomic.h>
#include <stddef.h>

typedef void (*Service)(void);
static _Atomic(Service) installed;

int nv2a_executor_service_install(Service service)
{
    Service previous = NULL;
    return service && (atomic_compare_exchange_strong(&installed, &previous, service) ||
                       previous == service);
}

void nv2a_executor_service_run(void)
{
    Service service = atomic_load_explicit(&installed, memory_order_acquire);
    if (service) service();
}
