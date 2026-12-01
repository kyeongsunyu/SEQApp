#pragma once

//////////////////////////////////////////////////////////////////////////
// One line at startup saying exactly which binary is running.
//
// Twice now a day has gone into testing a fix that was not in the executable:
// the pull landed somewhere else, or the build output did not reach
// C:\WORK\SEQApp.exe, and the only way to tell was to recognise a printf that
// had been reworded three commits earlier. A screenshot of the console should
// answer "is this the new build?" on its own.
//
// The commit comes from GitStamp.h, written before every compile by the
// GitStamp target in SEQApp.vcxproj. If git is not on PATH, or the source was
// unpacked rather than cloned, the header says so and the build time still
// stands on its own.
//
// Rewriting that header on every build is also what keeps __DATE__ and
// __TIME__ honest: it makes this one file recompile every time, so the stamp
// is never left over from an earlier build of a file nobody touched.
//////////////////////////////////////////////////////////////////////////
const char* SeqAppBuildStamp(void);
void        SeqAppPrintBuildStamp(void);
