#ifndef ENGINE_TIMES_H
#define ENGINE_TIMES_H

// Tells perf.log which part of the engine a turn, a save or a start spends its
// time in. The linker sends the calls of some engine functions through here, see
// ENGINE_WRAPPED in the Makefile, so that Freeciv itself stays as it is.

// Writes the parts since the last call to perf.log, the longest first, and starts
// again. Main thread, only while the engine is not busy.
void engine_times_log(void);

// For the parts of a save. Server thread. leave() takes what enter() returned.
typedef enum { TIMES_SAVE_COLLECT, TIMES_SAVE_WRITE, TIMES_TIDY } TimesOwn;
int  engine_times_enter(TimesOwn part);
void engine_times_leave(int before);

#endif // ENGINE_TIMES_H
