#ifndef SOMBIE_TESTS_BRIDGING_HEADER_H
#define SOMBIE_TESTS_BRIDGING_HEADER_H
#include "../App/C/sombie_internal.h"

int sombie_test_shim_tables(void);
int sombie_test_elf_loader(void);
int sombie_test_jni_table(void);
int sombie_test_pthread_and_errno(void);
int sombie_test_zip_import(void);
int sombie_test_exec_probe(void);
int sombie_test_last_failure(char *buf, int len);
#endif
