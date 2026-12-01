#include "CLASS_TRIGGER.h"
#include <math.h>

//==========================================================================
//  Optional AXC calls, resolved from the loaded AXL.dll
//
//  See the note in CLASS_TRIGGER.h. Linking these implicitly would make the
//  whole application fail to load on a site whose AXL lacks them; resolving
//  them here degrades to a log line instead.
//==========================================================================

typedef DWORD (__stdcall *PFN_AXC_CH_DW)  (long, DWORD);
typedef DWORD (__stdcall *PFN_AXC_PATTERN)(long, long, DWORD);
typedef DWORD (__stdcall *PFN_AXC_CH_DWP) (long, DWORD*);
typedef DWORD (__stdcall *PFN_AXC_CH)     (long);
typedef DWORD (__stdcall *PFN_AXC_CH_LP)  (long, long*);

static PFN_AXC_CH_DW  g_pfnSetOutport    = NULL;
static PFN_AXC_CH_DWP g_pfnGetOutport    = NULL;
static PFN_AXC_CH_DW  g_pfnSetEncInput   = NULL;
static PFN_AXC_CH     g_pfnCountClear    = NULL;
static PFN_AXC_CH_LP  g_pfnReadCount     = NULL;
static PFN_AXC_PATTERN g_pfnPatternShot   = NULL;
static bool           g_bOptionalChecked = false;

static void ResolveOptionalAxc(void)
{
	if (g_bOptionalChecked) {
		return;
	}
	g_bOptionalChecked = true;

	// AXL is linked in, so it is already mapped. Ask for that instance rather
	// than loading a second copy which might not be the one AXL calls go to.
	HMODULE hAxl = GetModuleHandleA("AXL.dll");
	if (hAxl == NULL) {
		hAxl = LoadLibraryA("AXL.dll");
	}
	if (hAxl == NULL) {
		printf("[TRIGGER] AXL.dll handle unavailable - optional counter calls disabled\n");
		return;
	}

	g_pfnSetOutport  = (PFN_AXC_CH_DW) GetProcAddress(hAxl, "AxcTriggerSetTriggerOutport");
	g_pfnGetOutport  = (PFN_AXC_CH_DWP)GetProcAddress(hAxl, "AxcTriggerGetTriggerOutport");
	g_pfnSetEncInput = (PFN_AXC_CH_DW) GetProcAddress(hAxl, "AxcTriggerSetEncoderInput");
	g_pfnCountClear  = (PFN_AXC_CH)    GetProcAddress(hAxl, "AxcTriggerSetTriggerCountClear");
	g_pfnReadCount   = (PFN_AXC_CH_LP) GetProcAddress(hAxl, "AxcTriggerReadTriggerCount");
	g_pfnPatternShot = (PFN_AXC_PATTERN)GetProcAddress(hAxl, "AxcTriggerPatternShot");

	char szVer[128];
	memset(szVer, 0, sizeof(szVer));
	if (AxlGetLibVersion(szVer) == AXT_RT_SUCCESS) {
		printf("[TRIGGER] AXL library version %s\n", szVer);
	}

	printf("[TRIGGER] optional AXC calls : SetTriggerOutport %s, GetTriggerOutport %s,"
		   " SetEncoderInput %s, SetTriggerCountClear %s, ReadTriggerCount %s, PatternShot %s\n",
		   (g_pfnSetOutport  != NULL) ? "yes" : "NO",
		   (g_pfnGetOutport  != NULL) ? "yes" : "NO",
		   (g_pfnSetEncInput != NULL) ? "yes" : "NO",
		   (g_pfnCountClear  != NULL) ? "yes" : "NO",
		   (g_pfnReadCount   != NULL) ? "yes" : "NO",
		   (g_pfnPatternShot != NULL) ? "yes" : "NO");
}

bool CAjinTrigger::HasOutportApi(void)
{
	ResolveOptionalAxc();
	return (g_pfnSetOutport != NULL);
}

bool CAjinTrigger::HasTriggerCountApi(void)
{
	ResolveOptionalAxc();
	return (g_pfnReadCount != NULL);
}

CAjinTrigger::CAjinTrigger()
{
	ResolveOptionalAxc();

	// Nothing has been armed yet, so nothing is counting.
	m_bTimerCountConfirmed = false;

	// Stays zero unless a counter module actually reports channels, so every
	// periodic mode call refuses instead of driving a channel that is not there.
	lCntChannelCounts = 0;

	// Each failure path says why. Reporting nothing made a board-less PC look
	// identical to a wiring fault, which cost a debugging session.
	if (!AxlIsOpened()) {
		printf("[TRIGGER] AXL not opened - counter trigger unavailable\n");
		return;
	}

	DWORD uStatus = 0;
	DWORD dwCode  = AxcInfoIsCNTModule(&uStatus);
	if (dwCode != AXT_RT_SUCCESS) {
		printf("[TRIGGER] AxcInfoIsCNTModule() failed, code 0x%lx\n", dwCode);
		return;
	}
	if (uStatus != STATUS_EXIST) {
		printf("[TRIGGER] CNT module not found - counter trigger unavailable\n");
		return;
	}

	dwCode = AxcInfoGetTotalChannelCount(&lCntChannelCounts);
	if (dwCode != AXT_RT_SUCCESS) {
		lCntChannelCounts = 0;
		printf("[TRIGGER] AxcInfoGetTotalChannelCount() failed, code 0x%lx\n", dwCode);
		return;
	}
	printf("[TRIGGER] CNT module ready, %ld channel(s)\n", lCntChannelCounts);
}

CAjinTrigger::~CAjinTrigger()
{
	
}

bool CAjinTrigger::SetTriggerActPos(int nTableNo, double fActPos = 0.0, double fUPP = 0.001)
{
//	DWORD uStatus;

	// Motor Unit / Pulse
	if (AXT_RT_SUCCESS != AxcMotSetMoveUnitPerPulse(nTableNo, fUPP)){
		return false;
	}

	// Motor Encoder Count Reset
	if (AXT_RT_SUCCESS != AxcStatusSetActPos(nTableNo, fActPos))
	{
		return false;
	}
	return true;
}

bool CAjinTrigger :: SetTriggerEncReverse(int nTableNo, bool bRevers = true)
{
	DWORD uStatus;

	DWORD dwReverse = (bRevers) ? 0x01 : 0x00;

	uStatus = AxcSignalSetEncReverse(nTableNo, dwReverse);
	if (uStatus == AXT_RT_SUCCESS) {
		return true;
	}

	return false;

}
bool CAjinTrigger::SetTriggerOnOff(int nModNo, int nTableNo, bool bEnable)
{
	DWORD uStatus;
	DWORD uEnable;

	uEnable = bEnable ? 1 : 0;
	uStatus = AxcTableSetEnable(nModNo, nTableNo, uEnable);
	if (uStatus == AXT_RT_SUCCESS) {
		return true;
	}
	return false;
}

bool CAjinTrigger::SetTriggerOutPort(int nModNo, int nTableNo, int nTrigOutPortNo)
{
	DWORD uStatus;

	uStatus = AxcTableSetTriggerOutport(nModNo, nTableNo, nTrigOutPortNo);
	if (uStatus == AXT_RT_SUCCESS) {
		return true;
	}
	return false;
}

bool CAjinTrigger::SetTriggerConfig(int nModNo, int nTableNo, int nEncoderPortNo, int nTrigOutPortNo, double fPulsWidthUS)
{
//	DWORD uStatus;

	//< Encoder 4채배 설정
	if (AXT_RT_SUCCESS != AxcSignalSetEncInputMethod(nTableNo, 3)){
		return false;
	}

	//< 카운터 모듈의 각 테이블에 할당 할 엔코더 소스 설정
	if (AXT_RT_SUCCESS != AxcSignalSetEncSource(nTableNo, 0)){
		return false;
	}

	//< 카운터 모듈의 각 테이블에 할당 할 엔코더 출력 포트 설정
	if (AXT_RT_SUCCESS != AxcTableSetTriggerOutport(nModNo, nTableNo, nTrigOutPortNo)){
		return false;
	}

	//< 카운터 모듈의 각 테이블에 할당 할 엔코더 입력 포트 설정
	if (AXT_RT_SUCCESS != AxcTableSetEncoderInput(nModNo, nTableNo, nEncoderPortNo, nEncoderPortNo)){
		return false;
	}

	//< 카운터 모듈의 각 테이블에 할당 할 엔코더 입력 포트 설정
	if (AXT_RT_SUCCESS != AxcTableSetTriggerLevel(nModNo, nTableNo, 1)){
		return false;
	}

	//< Trigger Mode : CCGC_CNT_VECTOR_TRIGGER (지정한 트리거 위치에 설정한 허용 범위와 벡터 방향이 일치할 때 트리거를 출력하는 모드)
	if (AXT_RT_SUCCESS != AxcTableSetTriggerMode(nModNo, nTableNo, 0)){
		return false;
	}

	//< 카운터 모듈의 각 테이블에 할당 할 Data Clear 설정
	if (AXT_RT_SUCCESS != AxcTableSetTriggerDataClear(nModNo, nTableNo)){
		return false;
	}

	//< Trigger Plus Width [uS]
	if (AXT_RT_SUCCESS != AxcTableSetTriggerTime(nModNo, nTableNo, fPulsWidthUS)){
		return false;
	}

	//< Trigger Position Error Range : default 1 puls
	if (AXT_RT_SUCCESS != AxcTableSetErrorRange(nModNo, nTableNo, 0.005000)){
		return false;
	}
	return true;
}

bool CAjinTrigger::StartTrigger(int nModNo, int nTableNo, int nTrigCount, double fTrigStartPos, double fTrigDistance)
{

	// fPos[], nTrigOutCount[] and fTrigInterval[] below hold MAX_TRIGGER_POS
	// entries and fTrigData[] twice that. Without the upper bound a larger
	// nTrigCount walks straight off the end of the stack frame.
	if (nTrigCount <= 0 || nTrigCount > MAX_TRIGGER_POS){
		return false;
	}

	// 트리거 간격 미입력 확인
	if (fTrigDistance <= 0){
		return false;
	}

	double fPos[MAX_TRIGGER_POS];
	long nTrigOutCount[MAX_TRIGGER_POS];
	double fTrigInterval[MAX_TRIGGER_POS];

	for (int nInd = 0; nInd < nTrigCount; nInd++){
		fPos[nInd] = fTrigStartPos + (fTrigDistance * nInd);
		nTrigOutCount[nInd] = 1;
		fTrigInterval[nInd] = 50;
	}

	double fTrigData[MAX_TRIGGER_POS * 2];
	for (int nInd = 0; nInd < nTrigCount; nInd++){
		fTrigData[nInd * 2] = fPos[nInd];
		fTrigData[(nInd * 2) + 1] = fPos[nInd];
	}

	//< Set Trigger Position, Count, Interval
	 //- 정상 실행시 자동으로 트리거 활성화 됨. (TriggerOnOff(true))
	if (AXT_RT_SUCCESS != AxcTableSetTriggerData(nModNo, nTableNo, -1, nullptr, nullptr, nullptr))
	{
		return false;
	}
	if (AXT_RT_SUCCESS != AxcTableSetTriggerData(nModNo, nTableNo, nTrigCount, fTrigData, nTrigOutCount, fTrigInterval))
	{
		return false;
	}
	SetTriggerOnOff(nModNo, nTableNo, true);

	return true;

}

//==========================================================================
//  Periodic mode : continuous position synchronised line scan trigger
//
//  AxcTriggerSetFunction(ch, 0x03) puts SIO-HPC4 into position period mode.
//  The counter emits a pulse every dPitch of travel entirely in hardware, so
//  there is no position table to fill and no ceiling on the trigger count -
//  a 200 mm scan at 5 um pitch yields 40,000 triggers from the same setup a
//  10 trigger scan uses.
//
//  SIO-HPC4 has no distance-periodic trigger mode (that one belongs to
//  CNT_RECAT_SC_10), and its PATTERN mode is a frequency timer rather than a
//  position trigger, so this is the only mode here that follows the encoder.
//==========================================================================

bool CAjinTrigger::IsChannelValid(long lChannelNo) const
{
	return (lChannelNo >= 0 && lChannelNo < lCntChannelCounts);
}

bool CAjinTrigger::IsPitchIntegerCounts(double dPitch, double dUPP,
										double* dpCounts, double* dpErrorRatio)
{
	if (dUPP <= 0.0 || dPitch <= 0.0) {
		return false;
	}

	double dCounts  = dPitch / dUPP;
	double dNearest = floor(dCounts + 0.5);

	if (dNearest < 1.0) {
		return false;
	}

	if (dpCounts != nullptr) {
		*dpCounts = dCounts;
	}
	if (dpErrorRatio != nullptr) {
		*dpErrorRatio = fabs(dCounts - dNearest) / dNearest;
	}

	return (fabs(dCounts - dNearest) <= dNearest * 1e-6);
}

//==========================================================================
//  The SIO-HPC4 trigger register
//
//  Ajinextek's own "CS_Function_Example Guide - Counter Trigger" states this
//  in prose rather than leaving it to be found in an EzSpy trace, and it is
//  worth quoting because two parts of it were guessed at here:
//
//    - the register holds the settings, by bit: trigger mode in bits 4 and 5,
//      active level in bit 0, direction check in bits 6 and 7
//
//    - bit 1 affects the trigger output and "is reset to 0 when the PC is shut
//      down, so it must be set" - which is exactly the symptom this project
//      spent days on, every call returning success with a dead output pin
//
//    - the address pair is per channel: channels 0 and 1 read command 22 and
//      write command 150; channels 2 and 3 read 54 and write 182
//
//  The last of those was hard coded to 22/150 here. Only channel 0 is wired on
//  this machine, so nothing was wrong yet - but a scan moved to channel 2
//  would have written channel 0's register and left its own output dead, with
//  no error anywhere.
static DWORD TriggerRegReadCmd(long lChannelNo)
{
	return (lChannelNo <= 1) ? 22 : 54;
}
static DWORD TriggerRegWriteCmd(long lChannelNo)
{
	// 150 = 22 | 0x80, 182 = 54 | 0x80: the same register through its write
	// alias.
	return (lChannelNo <= 1) ? 150 : 182;
}

// Set bit 1, and report what the register says the channel is actually doing.
// The mode in bits 4-5 is read back from the hardware rather than from the API
// call that was just made, which is the only way to tell an API mode number
// that was accepted from one that was understood.
static bool TriggerRegApply(long lChannelNo, const char* pszWhen)
{
	WORD  wData = 0;
	DWORD dwCode = AxcKeGetCommandData16(lChannelNo, TriggerRegReadCmd(lChannelNo), &wData);
	if (dwCode != AXT_RT_SUCCESS) {
		printf("[TRIGGER] ch%ld : AxcKeGetCommandData16(%lu) failed, code %lu\n",
			   lChannelNo, TriggerRegReadCmd(lChannelNo), dwCode);
		return false;
	}

	const WORD wWanted = (WORD)(wData | 0x0002);
	dwCode = AxcKeSetCommandData16(lChannelNo, TriggerRegWriteCmd(lChannelNo), wWanted);
	if (dwCode != AXT_RT_SUCCESS) {
		printf("[TRIGGER] ch%ld : AxcKeSetCommandData16(%lu, 0x%04X) failed, code %lu\n",
			   lChannelNo, TriggerRegWriteCmd(lChannelNo), (unsigned int)wWanted, dwCode);
		return false;
	}

	WORD wBack = 0;
	AxcKeGetCommandData16(lChannelNo, TriggerRegReadCmd(lChannelNo), &wBack);

	printf("[TRIGGER] ch%ld register %lu %s : 0x%04X -> 0x%04X (reads 0x%04X)"
		   " mode bits[5:4]=%u, level bit0=%u, dircheck bits[7:6]=%u, output bit1=%u\n",
		   lChannelNo, TriggerRegReadCmd(lChannelNo),
		   (pszWhen != NULL) ? pszWhen : "",
		   (unsigned int)wData, (unsigned int)wWanted, (unsigned int)wBack,
		   (unsigned int)((wBack >> 4) & 0x3),
		   (unsigned int)(wBack & 0x1),
		   (unsigned int)((wBack >> 6) & 0x3),
		   (unsigned int)((wBack >> 1) & 0x1));

	if ((wBack & 0x0002) == 0) {
		printf("[TRIGGER] ch%ld : bit 1 did not stay set. The output stage is not"
			   " connected and no trigger setting will reach the pin.\n", lChannelNo);
		return false;
	}
	return true;
}

// Ajinextek's counter trigger guide documents AxcTriggerSetTime as
// [10 .. 50,000] us - but in its SIO-CN2CH section, with no range given for
// SIO-HPC4. Whether that floor applied here was an open question, and at a
// 15.625 us period it was a blocking one: a pulse silently widened from 1 us to
// 10 us is 64 % duty, and the guide's own measurement shows the board DROPS
// triggers above 50 % rather than merging them - 21 of 50 in its example. An
// image would have come out missing a third of its lines with nothing anywhere
// to say why.
//
// Measured on this machine, 2026-09-30: the SIO-HPC4L takes pulse widths down
// to 1 us. The CN2CH floor does not apply. SCANTRIGGER_PULSE_MIN_US is 1.0,
// which is now the measured floor rather than a guess at one.
//
// The readback stays. It costs one call, it is the only thing between a width
// the caller validated and a width the board actually holds, and the next board
// or the next AXL need not behave like this one.
static bool CheckPulseWidth(long ch, double dAskedUS, double dPeriodUS)
{
	double dGotUS = 0.0;
	if (AXT_RT_SUCCESS != AxcTriggerGetTime(ch, &dGotUS)) {
		printf("[TRIGGER] ch%ld : AxcTriggerGetTime failed, the pulse width cannot be"
			   " confirmed\n", ch);
		return true;      // not knowing is not the same as knowing it is wrong
	}
	if (fabs(dGotUS - dAskedUS) <= 0.05) {
		return true;
	}

	// 1 us is confirmed to go through on this board, so a mismatch here is the
	// board doing something unexpected rather than the known CN2CH floor.
	printf("[TRIGGER] ch%ld : asked for a %.3f us pulse, the board holds %.3f us.\n",
		   ch, dAskedUS, dGotUS);

	if (dPeriodUS > 0.0) {
		printf("[TRIGGER]  that is %.1f %% duty instead of %.1f %%.\n",
			   dGotUS / dPeriodUS * 100.0, dAskedUS / dPeriodUS * 100.0);

		if (dGotUS >= dPeriodUS * 0.5) {
			printf("[TRIGGER]  above 50 %% the board drops triggers rather than merging"
				   " them, so this scan would come out short. Refusing.\n");
			return false;
		}
	}
	printf("[TRIGGER]  still inside the duty limit, so the scan runs - but the pitch"
		   " is set by the rate, not by this, and the image is unaffected.\n");
	return true;
}

bool CAjinTrigger::StartPeriodicTrigger(const PERIODIC_TRIG_CFG& cfg)
{
	long ch = cfg.lChannelNo;

	if (!IsChannelValid(ch)) {
		printf("StartPeriodicTrigger: channel %ld out of range (0..%ld)\n",
			   ch, lCntChannelCounts - 1);
		return false;
	}
	if (cfg.dMoveUnitPerPulse <= 0.0 || cfg.dPitch <= 0.0) {
		printf("StartPeriodicTrigger: unit and pitch must be positive\n");
		return false;
	}
	if (cfg.dScanEnd <= cfg.dScanStart) {
		printf("StartPeriodicTrigger: block end %.4f must exceed start %.4f\n",
			   cfg.dScanEnd, cfg.dScanStart);
		return false;
	}
	if (cfg.dPulseWidthUS < 1.0) {
		// Anything shorter than 1 us the camera silently discards.
		printf("StartPeriodicTrigger: pulse width %.3f us is under the 1 us camera minimum\n",
			   cfg.dPulseWidthUS);
		return false;
	}

	double dCounts = 0.0;
	double dErr    = 0.0;
	if (!IsPitchIntegerCounts(cfg.dPitch, cfg.dMoveUnitPerPulse, &dCounts, &dErr)) {
		printf("StartPeriodicTrigger: pitch %.6f is %.4f encoder counts, not a whole number.\n"
			   "  The comparator rounds, leaving a systematic pitch error of %.3f %%.\n"
			   "  Choose MoveUnitPerPulse so that pitch / unit is an integer.\n",
			   cfg.dPitch, dCounts, dErr * 100.0);
		return false;
	}

	// Keep the output quiet while the channel is reconfigured.
	if (AXT_RT_SUCCESS != AxcTriggerSetEnable(ch, 0)) {
		return false;
	}

	//< Encoder source : physical input, A/B phase 4x, count direction
	if (g_pfnSetEncInput != NULL) {
		DWORD dwEncCode = g_pfnSetEncInput(ch, cfg.dwEncoderInput);
		if (dwEncCode != AXT_RT_SUCCESS) {
			printf("StartPeriodicTrigger: AxcTriggerSetEncoderInput(ch%ld, %lu) failed, code 0x%lx\n",
				   ch, cfg.dwEncoderInput, dwEncCode);
			return false;
		}
	}
	else {
		printf("[TRIGGER] ch%ld : AxcTriggerSetEncoderInput missing, relying on the"
			   " channel's own encoder input\n", ch);
	}
	if (AXT_RT_SUCCESS != AxcSignalSetEncInputMethod(ch, 0x03)) {
		return false;
	}
	if (AXT_RT_SUCCESS != AxcSignalSetEncSource(ch, 0x00)) {
		return false;
	}
	if (AXT_RT_SUCCESS != AxcSignalSetEncReverse(ch, cfg.bEncReverse ? 0x01 : 0x00)) {
		return false;
	}

	//< Everything below this line is in RAW ENCODER COUNTS, not mm.
	//
	//  AxcMotSetMoveUnitPerPulse is headed "API for SIO-CN2CH only" in AXC.h,
	//  and this is an SIO-HPC4L. Setting it returned success and changed
	//  nothing: the board read the unit back as 1.000000 while the block read
	//  back as raw counts. Writing mm and trusting the library to scale them
	//  put the block a factor of 1/unit away from where the counter actually
	//  runs, so the stage never entered it and not one trigger could fire.
	//
	//  Ask for 1.0 anyway, so that a board which does honour the call is left
	//  in the same counts-are-counts state as this one, and do the mm to count
	//  conversion here where it can be printed and checked.
	AxcMotSetMoveUnitPerPulse(ch, 1.0);

	const double dCountsPerMM = 1.0 / cfg.dMoveUnitPerPulse;
	const double dLowerCnt = cfg.dScanStart * dCountsPerMM;
	const double dUpperCnt = cfg.dScanEnd   * dCountsPerMM;
	const double dPitchCnt = floor(cfg.dPitch * dCountsPerMM + 0.5);

	// The pulse width is what the caller asked for, not what this function
	// would have preferred. It used to be raised towards 10 us here, which was
	// right while nobody could enter one and wrong the moment somebody could:
	// only the camera datasheet knows what the camera needs, and silently
	// widening a number the operator typed is not a service.
	//
	// The caller checks it against the line period. Printing the period here
	// too is what tells the person at the scope where to set the timebase,
	// which is how a pulse train that was there all along got missed once.
	const double dPulseUS = cfg.dPulseWidthUS;
	if (cfg.dLineRateHz > 0.0) {
		const double dPeriodUS = 1.0e6 / cfg.dLineRateHz;
		printf("[TRIGGER] ch%ld pulse %.2f us every %.1f us (%.0f Hz), %.1f %% duty."
			   " On a scope: rising edge, NORMAL sweep, %.0f us/div or faster.\n",
			   ch, dPulseUS, dPeriodUS, cfg.dLineRateHz,
			   dPulseUS / dPeriodUS * 100.0,
			   (dPulseUS < 10.0) ? 20.0 : dPeriodUS / 4.0);
	}

	//< Position period mode
	if (AXT_RT_SUCCESS != AxcTriggerSetFunction(ch, 0x03)) {
		return false;
	}

	//< The step this driver was missing, and the reason the trigger pin stayed
	//  quiet while every call above returned success. Found first in an EzSpy
	//  trace of EzManager's CounterAgent, and since confirmed in prose by
	//  Ajinextek's own counter trigger guide - which also gives the per channel
	//  addresses and says bit 1 is cleared by a PC shutdown, so it has to be
	//  set again every time. See TriggerRegApply().
	if (!TriggerRegApply(ch, "periodic")) {
		return false;
	}

	//< Period, pulse width, then upper and lower - one call each, in exactly the
	//  order EzSpy caught EzManager's CounterAgent using:
	//
	//      AxcTriggerSetPosPeriod / AxcTriggerSetTime
	//      AxcTriggerSetBlockUpperPos / AxcTriggerSetBlockLowerPos
	//
	//  This driver used AxcTriggerSetBlock(lower, upper, pitch) instead, which
	//  writes the same three values in one call. CounterAgent is now the only
	//  thing on this machine known to have produced a pulse train, so stop
	//  differing from it on a detail that cannot be checked from here.
	if (AXT_RT_SUCCESS != AxcTriggerSetPosPeriod(ch, dPitchCnt)) {
		printf("StartPeriodicTrigger: AxcTriggerSetPosPeriod(ch%ld, %.0f) failed\n",
			   ch, dPitchCnt);
		return false;
	}
	if (AXT_RT_SUCCESS != AxcTriggerSetTime(ch, dPulseUS)) {
		printf("StartPeriodicTrigger: AxcTriggerSetTime(ch%ld, %.3f) failed\n", ch, dPulseUS);
		return false;
	}
	if (!CheckPulseWidth(ch, dPulseUS,
						 (cfg.dLineRateHz > 0.0) ? (1.0e6 / cfg.dLineRateHz) : 0.0)) {
		return false;
	}
	if (AXT_RT_SUCCESS != AxcTriggerSetBlockUpperPos(ch, dUpperCnt)) {
		printf("StartPeriodicTrigger: AxcTriggerSetBlockUpperPos(ch%ld, %.0f) failed\n",
			   ch, dUpperCnt);
		return false;
	}
	if (AXT_RT_SUCCESS != AxcTriggerSetBlockLowerPos(ch, dLowerCnt)) {
		printf("StartPeriodicTrigger: AxcTriggerSetBlockLowerPos(ch%ld, %.0f) failed\n",
			   ch, dLowerCnt);
		return false;
	}

	//< Read it straight back. This is the check that would have caught the unit
	//  problem on the first run instead of the fifth.
	double dGotLower = 0.0, dGotUpper = 0.0, dGotPitch = 0.0;
	if (AXT_RT_SUCCESS == AxcTriggerGetBlock(ch, &dGotLower, &dGotUpper, &dGotPitch)) {
		if (fabs(dGotLower - dLowerCnt) > 1.0 ||
			fabs(dGotUpper - dUpperCnt) > 1.0 ||
			fabs(dGotPitch - dPitchCnt) > 1.0) {
			printf("StartPeriodicTrigger: the board did not take the block.\n"
				   "  wrote %.0f .. %.0f counts, pitch %.0f\n"
				   "  read  %.0f .. %.0f counts, pitch %.0f\n"
				   "  The counter is not being programmed in the unit this code assumes.\n",
				   dLowerCnt, dUpperCnt, dPitchCnt, dGotLower, dGotUpper, dGotPitch);
			return false;
		}
	}

	//< Restrict to the scanning direction so vibration at rest cannot dither
	//  the counter across a period boundary and emit stray triggers.
	if (AXT_RT_SUCCESS != AxcTriggerSetDirectionCheck(ch, cfg.dwDirectionCheck)) {
		return false;
	}

	//< Output port, pulse width [us], active level
	//
	//  The port mask is what connects the comparator to a pin. It was being
	//  skipped, on the assumption that a channel always drives its own output;
	//  that assumption is what this call existing contradicts, and a mask left
	//  at zero produces exactly the symptom seen here - every setting accepted,
	//  nothing on the connector.
	if (g_pfnSetOutport != NULL) {
		DWORD dwPortCode = g_pfnSetOutport(ch, cfg.dwTriggerOutPort);
		if (dwPortCode != AXT_RT_SUCCESS) {
			printf("StartPeriodicTrigger: AxcTriggerSetTriggerOutport(ch%ld, 0x%lX) failed,"
				   " code 0x%lx\n", ch, cfg.dwTriggerOutPort, dwPortCode);
			return false;
		}
	}
	else {
		printf("[TRIGGER] ch%ld : AxcTriggerSetTriggerOutport missing, the trigger output"
			   " port mask cannot be set from here\n", ch);
	}
	if (AXT_RT_SUCCESS != AxcTriggerSetLevel(ch, cfg.dwTriggerLevel)) {
		return false;
	}

	// AxcTriggerSetTriggerOutCount is deliberately left alone: the AXC header
	// does not list it under SIO-HPC4, and periodic mode already emits exactly
	// one pulse per period.

	if (g_pfnCountClear != NULL) {
		g_pfnCountClear(ch);
	}

	if (AXT_RT_SUCCESS != AxcTriggerSetEnable(ch, 1)) {
		return false;
	}

	printf("Periodic trigger ch%ld : pitch %.5f mm = %.0f counts, block %.3f..%.3f mm"
		   " = %.0f..%.0f counts, %.1f us, expect %.0f triggers\n",
		   ch, cfg.dPitch, dPitchCnt, cfg.dScanStart, cfg.dScanEnd,
		   dLowerCnt, dUpperCnt, dPulseUS,
		   (cfg.dScanEnd - cfg.dScanStart) / cfg.dPitch);

	// Every call above returned success, which is exactly what it did while no
	// pulse ever reached the connector. Print what the board holds instead.
	ReportChannelConfig(ch, "armed");
	return true;
}

bool CAjinTrigger::StopPeriodicTrigger(long lChannelNo)
{
	if (!IsChannelValid(lChannelNo)) {
		return false;
	}
	return (AXT_RT_SUCCESS == AxcTriggerSetEnable(lChannelNo, 0));
}

//==========================================================================
//  Timer mode - AxcTriggerSetFunction(ch, 0x01)
//
//  The counter runs a free running oscillator onto the trigger pin. Nothing
//  about the encoder, the block or the direction is consulted, so every
//  position guarantee periodic mode gives is gone: the pitch is whatever the
//  stage travels between two pulses, and it is right only while the stage
//  holds the speed it was commanded.
//
//  What it buys is the one thing periodic mode cannot do. AxcTriggerSetFreq
//  takes a whole number of Hz over 1 Hz .. 500 kHz, and that is the only
//  quantised quantity in the mode - the encoder's 1 um step is not involved.
//  So a pitch periodic mode has to refuse, 18.1 um among them, is reachable
//  here: pick an integer rate and run the stage at pitch x rate.
//==========================================================================

// AxcTriggerSetFreq, from AXC.h: "Unit : Hz, Range : 1Hz ~ 500 kHz".
static const double TIMER_FREQ_MIN_HZ = 1.0;
static const double TIMER_FREQ_MAX_HZ = 500000.0;

// The function number that selects timer mode, and the one thing about this
// path that has never been confirmed by a pulse.
//
// AXC.h heads the SIO-HPC4 list "0x01 : timer mode". Ajinextek's counter
// trigger guide shows AxcTriggerSetFunction(0, 0) in both of its SIO-HPC4
// timer examples. 0x01 was chosen because the guide's examples are visibly
// copy-pasted and its Period Mode example carries the wrong comment.
//
// The register readback settles only that the write took: bits[5:4] come back
// as whatever was written, which proves nothing about what the silicon does
// with it. Periodic mode at 0x03 is proven by a scope; timer mode has never
// produced a pulse on this machine, so if everything else checks out this
// number is the remaining candidate. Set it to 0x00 and rebuild to try the
// guide's value - the log says which one is in use.
static const DWORD  TIMER_FUNCTION = 0x01;


bool CAjinTrigger::StartTimerTrigger(const PERIODIC_TRIG_CFG& cfg, double* dpActualRateHz)
{
	if (dpActualRateHz != NULL) {
		*dpActualRateHz = 0.0;
	}
	long ch = cfg.lChannelNo;

	if (!IsChannelValid(ch)) {
		printf("StartTimerTrigger: channel %ld out of range (0..%ld)\n",
			   ch, lCntChannelCounts - 1);
		return false;
	}
	if (cfg.dPulseWidthUS < 1.0) {
		printf("StartTimerTrigger: pulse width %.3f us is under the 1 us camera minimum\n",
			   cfg.dPulseWidthUS);
		return false;
	}

	// The rate has to be a whole number of Hz because that is what the call
	// takes. Refuse a fractional one here rather than letting the DWORD cast
	// truncate it: the caller is supposed to have chosen an integer and
	// trimmed the speed to suit, and silently keeping the wrong one of the two
	// would put the pitch out by the part that was dropped.
	const double dRounded = floor(cfg.dLineRateHz + 0.5);
	if (cfg.dLineRateHz < TIMER_FREQ_MIN_HZ || cfg.dLineRateHz > TIMER_FREQ_MAX_HZ) {
		printf("StartTimerTrigger: line rate %.3f Hz is outside the %.0f Hz .. %.0f Hz"
			   " AxcTriggerSetFreq range\n",
			   cfg.dLineRateHz, TIMER_FREQ_MIN_HZ, TIMER_FREQ_MAX_HZ);
		return false;
	}
	if (fabs(cfg.dLineRateHz - dRounded) > 1e-6) {
		printf("StartTimerTrigger: line rate %.6f Hz is not a whole number of Hz;"
			   " AxcTriggerSetFreq cannot express it\n", cfg.dLineRateHz);
		return false;
	}

	if (AXT_RT_SUCCESS != AxcTriggerSetEnable(ch, 0)) {
		return false;
	}

	//< Timer mode, and the two sources disagree about its number.
	//
	//  AXC.h heads the SIO-HPC4 list "0x01 : timer mode", and AXC.h is right
	//  about 0x03 for periodic mode - that one is proven on this machine by a
	//  scope. Ajinextek's counter trigger guide instead shows
	//  AxcTriggerSetFunction(0, 0) in both of its SIO-HPC4 timer examples, but
	//  those two examples are the same block copied twice, comment included,
	//  and its Period Mode example carries a comment naming absolute mode. The
	//  guide's example code is not reliable on this point; AXC.h is used.
	//
	//  It does not have to be settled by argument. The mode lives in bits 4-5
	//  of the trigger register, TriggerRegApply() reads those bits back from
	//  the hardware, and AxcTriggerGetFunction reports what the API believes -
	//  so a wrong number here shows up as the two disagreeing rather than as a
	//  scan that quietly does something else.
	DWORD dwCode = AxcTriggerSetFunction(ch, TIMER_FUNCTION);
	if (dwCode != AXT_RT_SUCCESS) {
		printf("StartTimerTrigger: AxcTriggerSetFunction(ch%ld, 0x%02lX) failed, code %lu.\n"
			   "  Timer mode is documented for SIO-HPC4 in both AXC.h and Ajinextek's"
			   " counter trigger guide, so a refusal here is this board's answer.\n"
			   "  TIMER_FUNCTION in CLASS_TRIGGER.cpp is where the other value is tried.\n",
			   ch, TIMER_FUNCTION, dwCode);
		return false;
	}
	printf("[TRIGGER] ch%ld : timer mode selected with AxcTriggerSetFunction = 0x%02lX"
		   " (TIMER_FUNCTION; the guide's examples use 0x00, AXC.h says 0x01)\n",
		   ch, TIMER_FUNCTION);

	DWORD dwGotMode = 0xFFFFFFFF;
	if (AXT_RT_SUCCESS == AxcTriggerGetFunction(ch, &dwGotMode) && dwGotMode != TIMER_FUNCTION) {
		printf("StartTimerTrigger: wrote mode 0x%02lX, AxcTriggerGetFunction reads 0x%lX.\n",
			   TIMER_FUNCTION, dwGotMode);
	}

	//< The same register write. Ajinextek's guide gives it for every SIO-HPC4
	//  trigger mode, timer included - its own timer mode example carries it -
	//  so this is not the periodic path's private workaround.
	if (!TriggerRegApply(ch, "timer")) {
		return false;
	}

	//< The rate, and what the board is willing to give.
	//
	//  AxcTriggerSetFreq takes whole Hz, but whole Hz is not what comes out:
	//  the hardware divides a fixed clock, so its reachable rates are C/N for
	//  integer N. Asking for 253,485 Hz on this board answers 253,807.11 -
	//  which is 100 MHz / 394 - and the gap to the next point down is 642 Hz,
	//  0.25 %.
	//
	//  That difference was being treated as a fault and the scan refused. It is
	//  not a fault, it is the hardware's resolution, and the answer to it is to
	//  run the stage at a speed that suits the rate the board can actually give
	//  rather than to insist on a rate it cannot.
	//
	//  Search downward, because the rate has to end up at or below the one
	//  asked for: the caller derived it from the speed the operator entered,
	//  and overshooting it would run the stage faster than they allowed. The
	//  step is relative because the grid is - the spacing is f/N - and it
	//  doubles because N is not known from here.
	double dGotHz  = 0.0;
	double dReqHz  = dRounded;
	double dMargin = 0.0005;

	for (int nTry = 0; nTry < 8; nTry++) {
		const DWORD dwTry = (DWORD)floor(dReqHz + 0.5);

		dwCode = AxcTriggerSetFreq(ch, dwTry);
		if (dwCode != AXT_RT_SUCCESS) {
			printf("StartTimerTrigger: AxcTriggerSetFreq(ch%ld, %lu) failed, code %lu\n",
				   ch, dwTry, dwCode);
			return false;
		}

		DWORD dwGot = 0;
		if (AXT_RT_SUCCESS != AxcTriggerGetFreq(ch, &dwGot) || dwGot == 0) {
			// Nothing to read back means nothing to correct against; take the
			// write at its word and say so.
			printf("[TRIGGER] ch%ld : AxcTriggerGetFreq unavailable, assuming %lu Hz."
				   " The pitch cannot be corrected for the board's rate grid.\n",
				   ch, dwTry);
			dGotHz = (double)dwTry;
			break;
		}

		dGotHz = (double)dwGot;
		if (dGotHz <= dRounded + 0.5) {
			break;                       // at or below what was asked for
		}

		dReqHz = dGotHz * (1.0 - dMargin);
		dMargin *= 2.0;
	}

	if (dGotHz <= 0.0) {
		printf("StartTimerTrigger: no usable rate could be set on ch%ld\n", ch);
		return false;
	}
	if (fabs(dGotHz - dRounded) > dRounded * 0.05) {
		// A grid step is a fraction of a percent. Five percent out is not the
		// grid, it is the board doing something else entirely.
		printf("StartTimerTrigger: asked for %.0f Hz and the board settled on %.2f Hz,"
			   " %.1f %% away. That is far too big to be its rate grid.\n",
			   dRounded, dGotHz, (dGotHz / dRounded - 1.0) * 100.0);
		return false;
	}

	const double dPeriodUS = 1.0e6 / dGotHz;

	if (fabs(dGotHz - dRounded) > 0.5) {
		printf("[TRIGGER] ch%ld : asked %.0f Hz, the board gives %.2f Hz (%+.4f %%)."
			   " The stage speed is corrected to suit, so the pitch stays exact.\n",
			   ch, dRounded, dGotHz, (dGotHz / dRounded - 1.0) * 100.0);
	}

	if (AXT_RT_SUCCESS != AxcTriggerSetTime(ch, cfg.dPulseWidthUS)) {
		printf("StartTimerTrigger: AxcTriggerSetTime(ch%ld, %.3f) failed\n",
			   ch, cfg.dPulseWidthUS);
		return false;
	}
	if (!CheckPulseWidth(ch, cfg.dPulseWidthUS, dPeriodUS)) {
		return false;
	}

	//< The pulse has to fit the period the board actually settled on, not the
	//  one that was asked for. Ajinextek's guide puts the limit at 50 % duty
	//  and shows triggers being DROPPED above it - 21 of 50 in its example -
	//  so this is checked against the real rate rather than the requested one.
	if (cfg.dPulseWidthUS >= dPeriodUS * 0.5) {
		printf("StartTimerTrigger: pulse %.2f us is %.0f %% of the %.3f us period"
			   " %.2f Hz gives. Ajinextek's guide puts the limit at 50 %%, above"
			   " which triggers are dropped rather than merged.\n",
			   cfg.dPulseWidthUS, cfg.dPulseWidthUS / dPeriodUS * 100.0,
			   dPeriodUS, dGotHz);
		return false;
	}

	if (dpActualRateHz != NULL) {
		*dpActualRateHz = dGotHz;
	}

	if (g_pfnSetOutport != NULL) {
		DWORD dwPortCode = g_pfnSetOutport(ch, cfg.dwTriggerOutPort);
		if (dwPortCode != AXT_RT_SUCCESS) {
			printf("StartTimerTrigger: AxcTriggerSetTriggerOutport(ch%ld, 0x%lX) failed,"
				   " code %lu\n", ch, cfg.dwTriggerOutPort, dwPortCode);
			return false;
		}
	}
	if (AXT_RT_SUCCESS != AxcTriggerSetLevel(ch, cfg.dwTriggerLevel)) {
		return false;
	}

	//< Timer Mode (Count): stop after exactly lTriggerCount pulses.
	//
	//  Ajinextek's counter trigger guide lists this as a mode of its own on
	//  SIO-HPC4 and sets the count through AxcKeSetCommandData32, command 244
	//  for channel 0 and one per channel after that.
	//
	//  It matters here because plain timer mode has no block: the cycle has to
	//  close the window by polling the counter, and that edge lands wherever a
	//  cycle pass happens to fall - about 111 lines of slop at 200 mm/s and
	//  18 um. Letting the hardware count the pulses makes the number of lines
	//  exact no matter when the software gets round to switching it off. The
	//  start still carries that jitter, but a scan that begins a fraction of a
	//  millimetre late is an image offset, while one with the wrong number of
	//  lines is an image of the wrong size.
	//< Confirmed, not merely written. The first version treated a successful
	//  write as a working count and a failed READBACK as nothing at all:
	//
	//      if (readback succeeded && value is wrong) -> refuse
	//
	//  so when the readback itself failed, the arm went on to announce
	//  "stopping after exactly N pulses" and the cycle switched off its own
	//  position close, which is the only other thing bounding the scan.
	//
	//  On this board that is exactly what happens. The write returns success,
	//  the immediate readback does not, and ReportChannelConfig a few lines
	//  later reads 18 back from a register that was handed 24673. Command 244
	//  is not the pulse count here, or this AXL does not reach it - AXL 4.2.0.2
	//  has none of the six optional AXC calls either.
	//
	//  So the count is treated as what it is: an optimisation that may not be
	//  available. It never refuses a scan - a scan bounded by the software
	//  window is worse than one bounded by hardware, not useless - and the
	//  cycle asks TimerCountConfirmed() before trusting it.
	m_bTimerCountConfirmed = false;
	if (cfg.lTriggerCount > 0) {
		const DWORD dwCountCmd = (DWORD)(244 + ch);
		dwCode = AxcKeSetCommandData32(ch, dwCountCmd, (DWORD)cfg.lTriggerCount);
		if (dwCode != AXT_RT_SUCCESS) {
			printf("[TRIGGER] ch%ld : AxcKeSetCommandData32(%lu, %ld) failed, code %lu."
				   " The board will not stop itself; the cycle closes the window.\n",
				   ch, dwCountCmd, cfg.lTriggerCount, dwCode);
		}
		else {
			DWORD dwGotCount = 0;
			const DWORD dwReadCode = AxcKeGetCommandData32(ch, dwCountCmd, &dwGotCount);
			if (dwReadCode != AXT_RT_SUCCESS) {
				printf("[TRIGGER] ch%ld : wrote %ld pulses to command %lu but cannot read"
					   " it back (code %lu), so it is not relied on. The cycle closes"
					   " the window.\n", ch, cfg.lTriggerCount, dwCountCmd, dwReadCode);
			}
			else if (dwGotCount != (DWORD)cfg.lTriggerCount) {
				printf("[TRIGGER] ch%ld : wrote %ld pulses to command %lu, reads back %lu."
					   " Command %lu is not the pulse count on this board, so it is not"
					   " relied on. The cycle closes the window.\n",
					   ch, cfg.lTriggerCount, dwCountCmd, dwGotCount, dwCountCmd);
			}
			else {
				m_bTimerCountConfirmed = true;
			}
		}
	}

	if (g_pfnCountClear != NULL) {
		g_pfnCountClear(ch);
	}

	// Configured, not started. Enabling here would start the pulse train while
	// the stage is still approaching, and in this mode the hardware has no
	// block to keep those pulses out of the image.
	if (m_bTimerCountConfirmed) {
		printf("Timer trigger ch%ld : %.2f Hz, period %.3f us, pulse %.2f us (%.1f %% duty),"
			   " stopping after exactly %ld pulses. Not started - the cycle opens the"
			   " window at the block entry.\n",
			   ch, dGotHz, dPeriodUS, cfg.dPulseWidthUS,
			   cfg.dPulseWidthUS / dPeriodUS * 100.0, cfg.lTriggerCount);
	}
	else if (cfg.lTriggerCount > 0) {
		printf("Timer trigger ch%ld : %.2f Hz, period %.3f us, pulse %.2f us (%.1f %% duty)."
			   " The board is NOT counting the pulses, so the cycle both opens and closes"
			   " the window and both edges carry one pass of jitter.\n",
			   ch, dGotHz, dPeriodUS, cfg.dPulseWidthUS,
			   cfg.dPulseWidthUS / dPeriodUS * 100.0);
	}
	else {
		printf("Timer trigger ch%ld : %.2f Hz, period %.3f us, pulse %.2f us (%.1f %% duty),"
			   " free running. Not started - the cycle opens and closes the window,"
			   " so both edges carry one pass of jitter.\n",
			   ch, dGotHz, dPeriodUS, cfg.dPulseWidthUS,
			   cfg.dPulseWidthUS / dPeriodUS * 100.0);
	}

	ReportChannelConfig(ch, "timer armed");
	return true;
}

// Open and close the window. In periodic mode the hardware does this from the
// block; here it is a software decision, and its jitter is one cycle of
// whatever calls it.
bool CAjinTrigger::SetTimerRunning(long lChannelNo, bool bRun)
{
	if (!IsChannelValid(lChannelNo)) {
		return false;
	}
	return (AXT_RT_SUCCESS == AxcTriggerSetEnable(lChannelNo, bRun ? 1 : 0));
}

bool CAjinTrigger::StopTimerTrigger(long lChannelNo)
{
	if (!IsChannelValid(lChannelNo)) {
		return false;
	}
	return (AXT_RT_SUCCESS == AxcTriggerSetEnable(lChannelNo, 0));
}

bool CAjinTrigger::ResetScanOrigin(long lChannelNo, double dPos)
{
	if (!IsChannelValid(lChannelNo)) {
		return false;
	}
	return (AXT_RT_SUCCESS == AxcStatusSetActPos(lChannelNo, dPos));
}

bool CAjinTrigger::GetActPos(long lChannelNo, double* dpPos)
{
	if (!IsChannelValid(lChannelNo) || dpPos == nullptr) {
		return false;
	}
	return (AXT_RT_SUCCESS == AxcStatusGetActPos(lChannelNo, dpPos));
}

bool CAjinTrigger::ClearTriggerCount(long lChannelNo)
{
	if (!IsChannelValid(lChannelNo)) {
		return false;
	}
	if (g_pfnCountClear == NULL) {
		return false;
	}
	return (AXT_RT_SUCCESS == g_pfnCountClear(lChannelNo));
}

bool CAjinTrigger::ReadTriggerCount(long lChannelNo, long* lpCount)
{
	if (!IsChannelValid(lChannelNo) || lpCount == nullptr) {
		return false;
	}
	*lpCount = 0;
	if (g_pfnReadCount == NULL) {
		return false;
	}
	return (AXT_RT_SUCCESS == g_pfnReadCount(lChannelNo, lpCount));
}

bool CAjinTrigger::SetTriggerOutPortMask(long lChannelNo, DWORD dwMask)
{
	if (!IsChannelValid(lChannelNo) || g_pfnSetOutport == NULL) {
		return false;
	}
	return (AXT_RT_SUCCESS == g_pfnSetOutport(lChannelNo, dwMask));
}

bool CAjinTrigger::ReadOutputState(long lChannelNo, bool* pbOn, DWORD* pdwCode)
{
	if (pdwCode != NULL) {
		*pdwCode = 0;
	}
	if (!IsChannelValid(lChannelNo) || pbOn == NULL) {
		return false;
	}
	DWORD dwStatus = 0;
	const DWORD dwRet = AxcStatusGetChannel(lChannelNo, &dwStatus);
	if (pdwCode != NULL) {
		*pdwCode = dwRet;
	}
	if (AXT_RT_SUCCESS != dwRet) {
		return false;
	}
	// AXC.h, AxcStatusGetChannel : bit 2 is the trigger output status.
	*pbOn = ((dwStatus & 0x04) != 0);
	return true;
}

bool CAjinTrigger::ForceOutput(long lChannelNo, bool bOn)
{
	if (!IsChannelValid(lChannelNo)) {
		return false;
	}
	// Two ways to move the line, because only one of them is proven on this
	// board. Changing the active level in EzManager's CounterAgent visibly
	// swings the pin between 0 V and 5 V on a scope, so AxcTriggerSetLevel
	// reaches the output stage for certain. AxcTriggerSetOutput is the call
	// meant for this, but the first test drove it with the trigger disabled
	// and produced nothing, so it has not been shown to work here.
	//
	// Drive both. Either one moving the pin answers the question the test is
	// asking, and the log says which call refused.
	const DWORD dwLevel = AxcTriggerSetLevel (lChannelNo, bOn ? 0x01 : 0x00);
	const DWORD dwOut   = AxcTriggerSetOutput(lChannelNo, bOn ? 0x01 : 0x00);

	if (dwLevel != AXT_RT_SUCCESS) {
		printf("[TRIGGER] AxcTriggerSetLevel(ch%ld, %d) failed, code 0x%lx\n",
			   lChannelNo, bOn ? 1 : 0, dwLevel);
	}
	if (dwOut != AXT_RT_SUCCESS) {
		printf("[TRIGGER] AxcTriggerSetOutput(ch%ld, %d) failed, code 0x%lx\n",
			   lChannelNo, bOn ? 1 : 0, dwOut);
	}
	return (dwLevel == AXT_RT_SUCCESS || dwOut == AXT_RT_SUCCESS);
}

//==========================================================================
//  The output stage is gated by AxcTriggerSetEnable.
//
//  AXC.h on AxcTriggerSetEnable: "Sets whether the trigger output will be
//  finally output according to the currently set function." The first output
//  test disabled the trigger before forcing the line, which is exactly the
//  switch that stops anything reaching the pin - a flat scope proved nothing.
//
//  Enabling is safe here because the stage does not move during the test, and
//  periodic mode only fires on encoder movement.
//==========================================================================
bool CAjinTrigger::PulseBurst(long lChannelNo, long lCount, DWORD dwFreqHz)
{
	if (!IsChannelValid(lChannelNo) || lCount <= 0 || dwFreqHz == 0) {
		return false;
	}
	if (g_pfnPatternShot == NULL) {
		printf("[TRIGGER] this AXL has no AxcTriggerPatternShot, cannot fire a"
			   " burst without moving the stage\n");
		return false;
	}

	// AXC.h: pattern shot enables the trigger itself if it is disabled, and
	// switches the channel into pattern mode. Put periodic mode back after.
	const DWORD dwCode = g_pfnPatternShot(lChannelNo, lCount, dwFreqHz);
	AxcTriggerSetFunction(lChannelNo, 0x03);

	if (dwCode != AXT_RT_SUCCESS) {
		printf("[TRIGGER] AxcTriggerPatternShot(ch%ld, %ld, %lu Hz) failed, code 0x%lx\n",
			   lChannelNo, lCount, dwFreqHz, dwCode);
		return false;
	}
	printf("[TRIGGER] ch%ld fired %ld pulses at %lu Hz from the board's own pulse\n"
		   "          generator, at the configured width and level, with nothing moving.\n"
		   "          Seen on a scope, the output stage and the pulse generator are both\n"
		   "          good and only the position comparator is left.\n",
		   lChannelNo, lCount, dwFreqHz);
	return true;
}

bool CAjinTrigger::BeginOutputTest(long lChannelNo)
{
	if (!IsChannelValid(lChannelNo)) {
		return false;
	}

	const DWORD dwCode = AxcTriggerSetEnable(lChannelNo, 1);
	if (dwCode != AXT_RT_SUCCESS) {
		printf("[TRIGGER] AxcTriggerSetEnable(ch%ld, 1) failed, code 0x%lx"
			   " - the output stage stays gated off and the test cannot drive the pin\n",
			   lChannelNo, dwCode);
		return false;
	}

	ForceOutput(lChannelNo, false);
	return true;
}

bool CAjinTrigger::EndOutputTest(long lChannelNo)
{
	if (!IsChannelValid(lChannelNo)) {
		return false;
	}
	AxcTriggerSetOutput(lChannelNo, 0x00);

	// The test moved the active level, so put the scanning polarity back.
	// Leaving it inverted would hand the camera the wrong edge.
	AxcTriggerSetLevel(lChannelNo, 1);
	return (AXT_RT_SUCCESS == AxcTriggerSetEnable(lChannelNo, 0));
}

//==========================================================================
//  What the board holds, read back from the board.
//
//  Written values and held values are not the same thing: the pulse train
//  stayed absent while every setter returned AXT_RT_SUCCESS. Each line below
//  carries the value that means "correct" so a wrong one is visible without
//  opening the header.
//==========================================================================
void CAjinTrigger::ReportChannelConfig(long lChannelNo, const char* pszWhen)
{
	if (!IsChannelValid(lChannelNo)) {
		printf("[TRIGGER] channel %ld out of range (0..%ld)\n",
			   lChannelNo, lCntChannelCounts - 1);
		return;
	}

	double dUnit  = 0.0, dLower = 0.0, dUpper = 0.0, dPitch = 0.0;
	double dPeriod = 0.0, dTime = 0.0, dPos = 0.0;
	DWORD  dwMethod = 0, dwSource = 0, dwReverse = 0, dwFunc = 0;
	DWORD  dwDir = 0, dwLevel = 0, dwEnable = 0, dwOutport = 0, dwStatus = 0;
	DWORD  dwFreq = 0;
	WORD   wReg = 0;
	long   lCount = 0;

	AxcMotGetMoveUnitPerPulse  (lChannelNo, &dUnit);
	AxcSignalGetEncInputMethod (lChannelNo, &dwMethod);
	AxcSignalGetEncSource      (lChannelNo, &dwSource);
	AxcSignalGetEncReverse     (lChannelNo, &dwReverse);
	AxcTriggerGetFunction      (lChannelNo, &dwFunc);
	AxcTriggerGetBlock         (lChannelNo, &dLower, &dUpper, &dPitch);
	AxcTriggerGetPosPeriod     (lChannelNo, &dPeriod);
	AxcTriggerGetDirectionCheck(lChannelNo, &dwDir);
	AxcTriggerGetTime          (lChannelNo, &dTime);
	AxcTriggerGetLevel         (lChannelNo, &dwLevel);
	AxcTriggerGetEnable        (lChannelNo, &dwEnable);
	AxcStatusGetActPos         (lChannelNo, &dPos);
	AxcKeGetCommandData16      (lChannelNo, TriggerRegReadCmd(lChannelNo), &wReg);
	AxcTriggerGetFreq          (lChannelNo, &dwFreq);

	//< Command 22 is channel 0's and channel 1's; channels 2 and 3 read 54, and
	//  asking 22 on them reports channel 0's register. Ask TriggerRegReadCmd,
	//  the same way the arm path does.
	//
	//  The mode comes from the board, not from what the caller meant to set:
	//  0x01 is timer, 0x03 is position period. Several fields below only mean
	//  something in one of the two, and this decides which ones get printed.
	const bool bTimerMode = (dwFunc == 0x01);

	printf("[TRIGGER] ===== channel %ld, read back from the board (%s) =====\n",
		   lChannelNo, (pszWhen != NULL) ? pszWhen : "");
	// 1.0 is correct here: AxcMotSetMoveUnitPerPulse is CN2CH-only, so this
	// board counts in raw encoder counts and every distance below is a count.
	printf("[TRIGGER]  unit/count  %.6f                 want 1.000000 (counts)\n", dUnit);
	printf("[TRIGGER]  enc method  %-4lu source %-4lu reverse %lu   want 3 / 0 / 0\n",
		   dwMethod, dwSource, dwReverse);
	printf("[TRIGGER]  function    %-4lu                       want %s\n",
		   dwFunc, bTimerMode ? "1 (timer)" : "3 (periodic)");
	if (bTimerMode) {
		//< There is no block and no pitch in this mode: the rate is a clock
		//  divider and the pulse count is the only bound. Printing the periodic
		//  fields here reported whatever the last periodic arm had left in them
		//  and read as a misconfiguration.
		printf("[TRIGGER]  rate        %lu Hz (period %.3f us)\n",
			   dwFreq, (dwFreq > 0) ? (1.0e6 / (double)dwFreq) : 0.0);

		DWORD dwCount = 0;
		if (AXT_RT_SUCCESS == AxcKeGetCommandData32(lChannelNo,
				(DWORD)(244 + lChannelNo), &dwCount)) {
			printf("[TRIGGER]  pulse count %lu%s\n", dwCount,
				   (dwCount == 0)
					   ? "   <-- free running, the cycle closes the window" : "");
		}
	}
	else {
		printf("[TRIGGER]  block       %.0f .. %.0f counts  pitch %.0f  period %.0f\n",
			   dLower, dUpper, dPitch, dPeriod);
	}
	// The direction check gates the block, so it means nothing in timer mode -
	// asking for 1 there sent people looking for a setting that does not apply.
	printf("[TRIGGER]  dir check   %-4lu pulse %.3f us  level %lu   want %s\n",
		   dwDir, dTime, dwLevel,
		   bTimerMode ? "n/a / >=1 / 1" : "1 / >=1 / 1");
	printf("[TRIGGER]  enable      %-4lu register %lu = 0x%04X   want 1 / bit1 set,"
		   " mode bits[5:4]=%u\n",
		   dwEnable, TriggerRegReadCmd(lChannelNo), (unsigned int)wReg,
		   (unsigned int)((wReg >> 4) & 0x3));

	if (g_pfnGetOutport != NULL && g_pfnGetOutport(lChannelNo, &dwOutport) == AXT_RT_SUCCESS) {
		// A mask of 0 routes the comparator to no pin at all, which looks
		// identical to a dead board on a scope.
		printf("[TRIGGER]  out port    0x%lX%s\n",
			   dwOutport, (dwOutport == 0) ? "   <-- NO OUTPUT PORT SELECTED" : "");
	}
	else {
		printf("[TRIGGER]  out port    not readable on this AXL\n");
	}

	// The block gates the output in position period mode only. In timer mode the
	// encoder position is context, never a reason the train cannot fire, and the
	// warning claimed otherwise on every timer-mode scan.
	printf("[TRIGGER]  enc pos     %.0f counts%s\n", dPos,
		   (!bTimerMode && (dPos < dLower || dPos > dUpper))
			   ? "   <-- OUTSIDE THE BLOCK, no trigger can fire here" : "");

	const DWORD dwStatCode = AxcStatusGetChannel(lChannelNo, &dwStatus);
	if (dwStatCode == AXT_RT_SUCCESS) {
		printf("[TRIGGER]  status 0x%lX : carry %d  borrow %d  TRIGGER OUT %d  latch %d\n",
			   dwStatus, (int)(dwStatus & 0x01), (int)((dwStatus >> 1) & 0x01),
			   (int)((dwStatus >> 2) & 0x01), (int)((dwStatus >> 3) & 0x01));
	}
	else {
		printf("[TRIGGER]  status      AxcStatusGetChannel refused, code 0x%lx"
			   " - the output line cannot be read back on this board\n", dwStatCode);
	}

	if (g_pfnReadCount != NULL && g_pfnReadCount(lChannelNo, &lCount) == AXT_RT_SUCCESS) {
		printf("[TRIGGER]  triggers emitted so far %ld\n", lCount);
	}
	else {
		printf("[TRIGGER]  triggers emitted so far : not readable on this AXL\n");
	}
	printf("[TRIGGER] =================================================\n");
}

double CAjinTrigger::CalcPitchError(double dTravel, long lTrigCount, double dPitch)
{
	if (lTrigCount <= 0 || dPitch <= 0.0) {
		return 0.0;
	}
	double dMeasured = dTravel / (double)lTrigCount;
	return (dMeasured - dPitch) / dPitch;
}
