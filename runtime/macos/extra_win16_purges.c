/* Hand-written stubs for the 11 MMSYSTEM/USER imports Oddballz pulls in that
 * pcrecomp's generic PURGE table does not cover. ne_link's gen_win16_stubs
 * checks that every generated stub has a known PASCAL stack purge; giving it
 * one shim per import both supplies the correct frame cleanup and keeps the
 * relift reproducible without editing the shared pcrecomp tree. */
#include "cpu.h"
#include "runtime_api.h"
#include <stdio.h>

#define STUB_BODY(name, purge) do { \
        static int seen; \
        if (!seen++) fprintf(stderr, "[win16] unimplemented: %s\n", name); \
        cpu->ax = 0; cpu->dx = 0; \
        cpu->sp = (uint16_t)(cpu->sp + 4 + (purge)); \
    } while (0)

void MMSYSTEM_MIDIOUTCACHEPATCHES(CPU *cpu) { STUB_BODY("MMSYSTEM.MIDIOUTCACHEPATCHES", 8); }
void MMSYSTEM_MIDIOUTCLOSE(CPU *cpu) { STUB_BODY("MMSYSTEM.MIDIOUTCLOSE", 2); }
void MMSYSTEM_MIDIOUTGETDEVCAPS(CPU *cpu) { STUB_BODY("MMSYSTEM.MIDIOUTGETDEVCAPS", 8); }
void MMSYSTEM_MIDIOUTOPEN(CPU *cpu) { STUB_BODY("MMSYSTEM.MIDIOUTOPEN", 12); }
void MMSYSTEM_MIDIOUTRESET(CPU *cpu) { STUB_BODY("MMSYSTEM.MIDIOUTRESET", 2); }
void MMSYSTEM_MIDIOUTSHORTMSG(CPU *cpu) { STUB_BODY("MMSYSTEM.MIDIOUTSHORTMSG", 6); }
void MMSYSTEM_WAVEOUTPAUSE(CPU *cpu) { STUB_BODY("MMSYSTEM.WAVEOUTPAUSE", 2); }
void MMSYSTEM_WAVEOUTRESTART(CPU *cpu) { STUB_BODY("MMSYSTEM.WAVEOUTRESTART", 2); }
void USER_CLOSEDRIVER(CPU *cpu) { STUB_BODY("USER.CLOSEDRIVER", 2); }
void USER_OPENDRIVER(CPU *cpu) { STUB_BODY("USER.OPENDRIVER", 6); }
void USER_SENDDRIVERMESSAGE(CPU *cpu) { STUB_BODY("USER.SENDDRIVERMESSAGE", 10); }
