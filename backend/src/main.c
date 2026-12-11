#define _POSIX_C_SOURCE 200809L

#include "db.h"
#include "router.h"

#include <civetweb.h>

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
  sigset_t signals;

  sigemptyset(&signals);
  sigaddset(&signals, SIGINT);
  sigaddset(&signals, SIGTERM);

  if (pthread_sigmask(SIG_BLOCK, &signals, NULL) != 0) {
    return EXIT_FAILURE;
  }

  db_t db = {0};

  if (db_open(&db) != 0) {
    return EXIT_FAILURE;
  }

  printf("[DB] Connected to PostgreSQL\n");

  const char *options[] = {"listening_ports",
                           "127.0.0.1:8080",
                           "num_threads",
                           "1",
                           "document_root",
                           "backend/public",
                           "enable_directory_listing",
                           "no",
                           "enable_keep_alive",
                           "no",
                           NULL};

  mg_init_library(0);

  struct mg_context *ctx = mg_start(NULL, NULL, options);

  if (ctx == NULL) {
    fprintf(stderr, "[HTTP] Server startup failed\n");

    mg_exit_library();
    db_close(&db);

    return EXIT_FAILURE;
  }

  router_register(ctx, &db);

  printf("[HTTP] Listening on 127.0.0.1:8080\n");
  printf("[HTTP] Workers: 1\n");
  printf("[SYS] Press Ctrl+C to stop\n");

  int received_signal;
  sigwait(&signals, &received_signal);

  printf("\n[SYS] Shutting down...\n");

  mg_stop(ctx);
  mg_exit_library();

  db_close(&db);

  printf("[SYS] Shutdown complete\n");

  return EXIT_SUCCESS;
}
