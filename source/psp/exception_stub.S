#include <pspimport.s>
IMPORT_START "ExceptionManagerForKernel", 0x00010000
IMPORT_FUNC "ExceptionManagerForKernel", 0x565c0b0e, sceKernelRegisterDefaultExceptionHandler
