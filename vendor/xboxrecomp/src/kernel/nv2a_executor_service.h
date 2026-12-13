/* One host service run by the NV2A ack executor when idle, on the thread
 * that owns the renderer, between push-buffer
 * invocations. The first installation wins. Own work: djultra64. */
#ifndef XBOXRECOMP_NV2A_EXECUTOR_SERVICE_H
#define XBOXRECOMP_NV2A_EXECUTOR_SERVICE_H

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when `service` is the installed one, 0 when another already is. */
int nv2a_executor_service_install(void (*service)(void));
/* Called by the executor loop; does nothing until a service is installed. */
void nv2a_executor_service_run(void);

#ifdef __cplusplus
}
#endif

#endif
