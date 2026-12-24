/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The Droidspaces containers a takeover boots. Zygone never enters one: a
 * container gets Zygone's folder with a bind mount, which Droidspaces makes. */
#include "zygone.h"

#include "guest_files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DROIDSPACES "/data/local/Droidspaces/bin/droidspaces"
#define CONTAINERS "/data/local/Droidspaces/Containers"

/* Every call has a limit, and SIGKILL (-k) for one that ignores it: Android's
 * way back goes through here, and Droidspaces' own daemon may be what hangs. */
pid_t container_pid(const char *name) {
  char out[64];
  const int status = RUN(out, sizeof(out), "timeout", "-k", "2", "10",
                         DROIDSPACES, "-n", name, "pid");
  if (status == 124 || status == 137) { /* timeout's own */
    fprintf(stderr, "Droidspaces does not say whether '%s' runs\n", name);
    return 0;
  }
  return status == 0 && atoi(out) > 0 ? atoi(out) : -1;
}

bool container_known(const char *name) {
  char path[256], line[256];
  const int size =
      snprintf(path, sizeof(path), CONTAINERS "/%s/container.config", name);
  if (size < 0 || size >= (int)sizeof(path) || strchr(name, '/')) {
    fprintf(stderr, "'%s' is not a container's name\n", name);
    return false;
  }
  for (char *c = path + sizeof(CONTAINERS); *c && *c != '/'; c++)
    if (*c == ' ')
      *c = '-'; /* as Droidspaces names its folders */
  FILE *config = fopen(path, "re");
  if (!config) {
    perror(path);
    return false;
  }
  bool host = false;
  while (fgets(line, sizeof(line), config))
    host |= !strcmp(line, "net_mode=host\n");
  fclose(config);
  if (!host)
    fprintf(stderr,
            "warning: '%s' has no host networking. Nothing joins a "
            "network for it while Android is gone.\n",
            name);
  return true;
}

/* Droidspaces keeps the bind in the container's settings, once however often it
 * is asked, so a later start without Zygone has it too. */
bool container_start(const char *name) {
  if (RUN(NULL, 0, "timeout", "-k", "5", "40", DROIDSPACES, "-n", name, "-B",
          HOST_DIR ":" GUEST_DIR, "start") == 0)
    return true;
  fprintf(stderr, "the container '%s' did not start\n", name);
  return false;
}

void container_stop(const char *name) {
  if (container_pid(name) < 0)
    return; /* it ended by itself */
  if (RUN(NULL, 0, "timeout", "-k", "5", "40", DROIDSPACES, "-n", name,
          "stop") != 0)
    fprintf(stderr, "the container '%s' did not stop\n", name);
}
