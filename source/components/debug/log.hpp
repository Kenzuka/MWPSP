#pragma once

// Logging entry points shared by platform code and the 3DS debug implementation.
void logf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void monitorOnce(const char* key, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void logFlush();
