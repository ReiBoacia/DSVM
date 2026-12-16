#ifndef DSVM_WIRE_H
#define DSVM_WIRE_H
#include <windows.h>
#include <stdint.h>
#include "dsvm/acceleration.h"
#define LRM_PROTOCOL 0x31525344u
typedef struct {uint32_t protocol,sequence;char text[768];} LrmQuestion;
typedef struct {uint32_t protocol,sequence,error,tokens,elapsed,backend;float logits[12];} LrmAnswer;
_Static_assert(sizeof(LrmQuestion)==776&&sizeof(LrmAnswer)==72,"LRM pipe format");
typedef struct {LrmAnswer result;SemDeviceInfo info;} LrmHello;
_Static_assert(sizeof(LrmHello)==204,"Worker handshake size");
#endif
