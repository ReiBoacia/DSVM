#ifndef DSVM_CONSOLE_H
#define DSVM_CONSOLE_H
#include "dsvm/analysis.h"
void print(DWORD stream, const wchar_t *format, ...);
void diagnostic(const wchar_t *path, const wchar_t *operation, DWORD code);
bool positive_size(const wchar_t *text, size_t *size);
bool cli_stopped(void);
bool cli_output_failed(void);
int analysis_cli(int argc, wchar_t **argv);
#endif
