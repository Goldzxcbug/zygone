/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* What a mistyped command line gets told, as Droidspaces tells it. */
#include "zygone.h"

#include <ctype.h>
#include <getopt.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void cli_error(const char *format, ...) {
  va_list ap;
  va_start(ap, format);
  fprintf(stderr, "[" C_RED "-" C_RESET "] ");
  vfprintf(stderr, format, ap);
  fputc('\n', stderr);
  va_end(ap);
}

/* Levenshtein distance, enough to catch a typo in a command or option. Past
 * 63 characters it calls the two unrelated. */
static size_t edit_distance(const char *a, const char *b) {
  size_t la = strlen(a), lb = strlen(b), row[64];
  if (la >= 64 || lb >= 64)
    return SIZE_MAX;
  for (size_t j = 0; j <= lb; j++)
    row[j] = j;
  for (size_t i = 1; i <= la; i++) {
    size_t diag = row[0];
    row[0] = i;
    for (size_t j = 1; j <= lb; j++) {
      size_t up = row[j], best = diag + (a[i - 1] != b[j - 1]);
      if (up + 1 < best)
        best = up + 1;
      if (row[j - 1] + 1 < best)
        best = row[j - 1] + 1;
      row[j] = best;
      diag = up;
    }
  }
  return row[lb];
}

/* Keeps cand in *best if it is the closest typo of word so far: at most two
 * edits, and fewer than word has letters, so "x" never turns into "show". */
static void closer(const char *word, const char *cand, const char **best,
                   size_t *best_d) {
  const size_t d = edit_distance(word, cand);
  if (d <= 2 && d < strlen(word) && d < *best_d) {
    *best = cand;
    *best_d = d;
  }
}

/* optopt is 0 for an unknown or ambiguous long option, which getopt has
 * stepped past, and otherwise the option's letter: an unknown one, or a known
 * one without its value. */
void cli_bad_option(char **argv, const struct option *options,
                    const char *optstring) {
  if (optopt) {
    const struct option *o = options;
    while (o->name && o->val != optopt)
      o++;
    if (!o->name || !strchr(optstring, optopt) || optopt == ':') {
      if (optopt < 127 && isgraph(optopt))
        cli_error("Unknown option: -%c. Run 'zygone help' for usage.", optopt);
      else
        cli_error("Unknown option. Run 'zygone help' for usage.");
    } else if (o->has_arg == no_argument) {
      cli_error("--%s takes no value", o->name);
    } else {
      cli_error("--%s (-%c) needs a value", o->name, optopt);
    }
    return;
  }
  /* "--name=value" or "--name": the value is not part of the mistake */
  char word[64];
  const char *arg = argv[optind - 1] + 2;
  snprintf(word, sizeof(word), "%.*s", (int)strcspn(arg, "="), arg);
  const size_t length = strlen(word);
  char matches[256] = "";
  const char *best = NULL;
  size_t best_d = SIZE_MAX;
  int count = 0;
  for (const struct option *o = options; o->name; o++) {
    if (strncmp(o->name, word, length) == 0) {
      const size_t used = strlen(matches);
      snprintf(matches + used, sizeof(matches) - used, "%s--%s",
               used ? ", " : "", o->name);
      count++;
    }
    closer(word, o->name, &best, &best_d);
  }
  if (count > 1)
    cli_error("Ambiguous option: --%s could be %s", word, matches);
  else if (best)
    cli_error("Unknown option: --%s. Did you mean --%s?", word, best);
  else
    cli_error("Unknown option: --%s. Run 'zygone help' for usage.", word);
}

bool cli_known_command(const char *command, const char *const *commands) {
  const char *best = NULL;
  size_t best_d = SIZE_MAX;
  for (const char *const *c = commands; *c; c++) {
    if (!strcmp(command, *c))
      return true;
    closer(command, *c, &best, &best_d);
  }
  if (best)
    cli_error("Unknown command: '%s'. Did you mean '%s'?", command, best);
  else
    cli_error("Unknown command: '%s'. Run 'zygone help' for usage.", command);
  return false;
}
