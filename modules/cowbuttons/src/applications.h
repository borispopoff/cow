#ifndef BUTTONS_APPLICATIONS_H
#define BUTTONS_APPLICATIONS_H
#include <stdbool.h>
#include <cJSON.h>

bool command_exists(const char *);
const char *application_string(const cJSON *, const char *);
cJSON *application_catalogue(void);
char *application_default(const char *);
cJSON *application_select(cJSON *, const char *, const char *, const char *);
#endif
