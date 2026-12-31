#pragma once
/* BUILD_NUMBER is raised by scripts/increment_version.py */
#define VERSION_MAJOR   3
#define VERSION_MINOR   1
#define BUILD_NUMBER    1

#define STRINGIFY(x) #x
#define TOSTRING(x) STRINGIFY(x)
#define VERSION_STRING  "v" TOSTRING(VERSION_MAJOR) "." TOSTRING(VERSION_MINOR) "." TOSTRING(BUILD_NUMBER)
