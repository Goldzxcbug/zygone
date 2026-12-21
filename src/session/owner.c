/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Which guest owns the screen. Every Droidspaces container has a PID namespace
 * of its own, since its init is its PID 1; the phone and its chroots share the
 * init's. So a client's namespace says whose it is, and the first client's is
 * the owner until its last client is gone. */
#include "zygone.h"

#include <stdio.h>
#include <sys/stat.h>

unsigned long long ns_of(pid_t pid) {
  char path[40];
  struct stat st;
  snprintf(path, sizeof(path), "/proc/%d/ns/pid", (int)pid);
  if (pid <= 0 || stat(path, &st) < 0)
    return 0;
  return (unsigned long long)st.st_ino;
}

bool owner_admit(struct owner *owner, pid_t pid, bool ours) {
  if (ours)
    return true;
  const unsigned long long ns = ns_of(pid);
  if (!ns)
    return false; /* gone already, or not ours to read: not let in blind */
  if (!owner->ns)
    owner->ns = ns;
  return ns == owner->ns;
}

void owner_release(struct owner *owner) { owner->ns = 0; }
