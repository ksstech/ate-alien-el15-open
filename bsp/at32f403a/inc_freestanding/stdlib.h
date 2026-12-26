#ifndef EL15_FS_STDLIB_H
#define EL15_FS_STDLIB_H
#include <stddef.h>
double strtod(const char *s, char **endptr);
long   strtol(const char *s, char **endptr, int base);
#endif
