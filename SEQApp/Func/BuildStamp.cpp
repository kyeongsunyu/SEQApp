#include "..\pch.h"
#include "BuildStamp.h"

// Written by the GitStamp target in SEQApp.vcxproj. Guarded, so the file
// still compiles in a tree where that target has not run.
#if defined(__has_include)
#  if __has_include("GitStamp.h")
#    include "GitStamp.h"
#  endif
#endif

#ifndef SEQAPP_GIT_DESC
#  define SEQAPP_GIT_DESC "no-git-stamp"
#endif

const char* SeqAppBuildStamp(void)
{
	static char szStamp[192];
	sprintf_s(szStamp, sizeof(szStamp), "commit %s, built %s %s",
			  SEQAPP_GIT_DESC, __DATE__, __TIME__);
	return szStamp;
}

void SeqAppPrintBuildStamp(void)
{
	printf("==========================================================\n");
	printf("[BUILD] SEQApp  %s\n", SeqAppBuildStamp());
	printf("==========================================================\n");
}
