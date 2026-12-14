#include <iostream>
#include <vector>
#include <string>
#include <algorithm>
#include <cmath>
#include <cstdlib>

// Define macro to substitute the embedded Arduino header with our local mock header
#include "Arduino.h"

// Instantiate the mock serial object
MockSerial Serial;
TwoWire Wire; // Changed from MockWire to TwoWire

// Include production headers directly
#include "common.h"
#include "messages.h"

// --- ANSI Escape Codes for Color Output ---
#define ANSI_GREEN "\033[32m"
#define ANSI_RED   "\033[31m"
#define ANSI_RESET "\033[0m"

// --- Unit Test Cases Configuration ---
struct TestCase {
	std::string input;
	std::string expected;
	bool breakDigits;
	uint8_t trackNum;
	uint8_t direction;
};

const std::vector<TestCase> testCases = {
	{ "#milepost", "3 4 6 . 9", true, 0, 0 },
	{ "#milepost", "346.9", false, 0, 0 },
	{ "#milepost:3.1", "3 4 6 . 9", true, 0, 0 },
	{ "#milepost:4.1", " 346.9", false, 0, 0 },
	{ "#milepost:-4.1", "346.9 ", false, 0, 0 },
	{ "#milepost:6.1", "   346.9", false, 0, 0 },
	{ "#milepost:-6.1", "346.9   ", false, 0, 0 },
	{ "#milepost:4.0", " 347", false, 0, 0 },
	{ "#milepost:-4.0", "347 ", false, 0, 0 },
	{ "#milepost:4.0", "3 4 7", true, 0, 0 },
	{ "#milepost:4.2", " 346.90", false, 0, 0 },
	{ "#milepost:-4.2", "346.90 ", false, 0, 0 },
	{ "#milepost:4.2", "3 4 6 . 9 0", true, 0, 0 },
	{ "#milepost:4", " 346.9", false, 0, 0 },
	{ "#axle", "4", false, 0, 0 },
	{ "#axle:3", "  4", false, 0, 0 },
	{ "#axles:-3", "1 2 4", true, 0, 0 },
	{ "#track", "Main 1", false, 0, 0 },
	{ "#track:4", "Main", false, 0, 0 },
	{ "#track:8", "  Main 1", false, 0, 0 },
	{ "#track:-8", "Main 1  ", false, 0, 0 },
	{ "#direction", "Northbound", false, 0, 1 },
	{ "#direction:4", "Sout", false, 0, 2 },
	{ "#direction:12", "  Northbound", false, 0, 1 },
	{ "#direction:-12", "Southbound  ", false, 0, 2 },
	{ "#direction", "", false, 0, 0 },
	{ "#direction", "", false, 0, 12 },
	{ "#speed", "4 5", true, 0, 0 },
	{ "#length", "5 4 2 0", true, 0, 0 },
	{ "#length", "5420", false, 0, 0 },
	{ "#length:5", " 5420", false, 0, 0 },
	{ "#length:-5", "5420 ", false, 0, 0 },
	{ "#temp", "72", false, 0, 0 },
	{ "#defectlist", "HOT_BOX DRAG_EQ", false, 0, 0 },
	{ "milepost #milepost speed #speed:3 mph", "milepost 346.9 speed  45 mph", false, 0, 0 },
	{ "Axles:#axles", "Axles:124", false, 0},
	{ "Axles:#axles\\Speed:#speed", "Axles:124\nSpeed:45", false, 0, 0 },
	{ "Axles:\\\\#axles", "Axles:\\124", false, 0, 0 },
	{ "#track: NO DEFECTS", "Main 1: NO DEFECTS", false, 0, 0 },
	{ "#track:- NO DEFECTS", "Main 1:- NO DEFECTS", false, 0, 0 },
	{ "Speed #speed:3.", "Speed  45.", false, 0, 0 },
	{ "MP #milepost:4.", "MP  346.9.", false, 0, 0 },
	{ "MP #milepost:4.0.", "MP  347.", false, 0, 0 },
	{ "#track:4.5", "Main.5", false, 0, 0 },
	{ "#defectlist: ok", "HOT_BOX DRAG_EQ: ok", false, 0, 0 },
	{ "#track:99999999999999", std::string(58, ' ') + "Main 1", false, 0, 0 },
	{ "#track:-2147483648", "Main 1" + std::string(58, ' '), false, 0, 0 },
	{ "#axle:99999999999999", std::string(63, ' ') + "4", false, 0, 0 }
};

int main() {
	DetectorConfiguration cfg;
	cfg.milepost = 3469;
	cfg.trackName[0] = "Main 1";
	cfg.trackName[1] = "Track 2";
	cfg.direction1Name = "Northbound";
	cfg.direction2Name = "Southbound";

	DataBundle data;
	data.axleCount = 4;
	data.totalAxles = 124;
	data.speed = 45;
	data.length = 5420;
	data.defects = {"HOT_BOX", "DRAG_EQ"};

	int passed = 0;
	int failed = 0;

	std::cout << "========================================" << std::endl;
	std::cout << "RUNNING CHOSEN TRANSFORM_MESSAGE TESTS  " << std::endl;
	std::cout << "========================================" << std::endl;

	for (size_t i = 0; i < testCases.size(); ++i) {
		const auto& tc = testCases[i];
		
		// Directly invoking the production method from messages.h
		std::string result;
		data.direction = tc.direction;
		transformMessage(tc.input, result, cfg, data, tc.trackNum, tc.breakDigits);

		bool isPass = (result == tc.expected);
		if (isPass) passed++; else failed++;

		std::cout << "Test #" << i + 1 << "\n";
		std::cout << "  Input   : \"" << tc.input << "\"\n";
		std::cout << "  Expected: \"" << tc.expected << "\"\n";
		std::cout << "  Result  : \"" << result << "\"\n";
		std::cout << "  Status  : ";
		if (isPass) {
			std::cout << ANSI_GREEN << "PASS" << ANSI_RESET << "\n";
		} else {
			std::cout << ANSI_RED << "FAIL" << ANSI_RESET << "\n";
		}
		std::cout << "----------------------------------------" << std::endl;
	}

	std::cout << "\nTest Summary: ";
	if (failed == 0) {
		std::cout << ANSI_GREEN << passed << " passed, " << failed << " failed." << ANSI_RESET << std::endl;
	} else {
		std::cout << ANSI_RED << passed << " passed, " << failed << " failed." << ANSI_RESET << std::endl;
	}

	std::cout << "\n========================================" << std::endl;
	std::cout << "RUNNING GET_UNIQUE_WORDS CONFIG TESTS   " << std::endl;
	std::cout << "========================================" << std::endl;

	MessageBundle testMsgs;
	testMsgs.entranceMsg = "Equipment Defect Detector";

	DetectorConfiguration customCfg;
	customCfg.trackName[0] = "Front Range";
	customCfg.trackName[1] = "Siding 4";
	customCfg.direction1Name = "Outbound";
	customCfg.direction2Name = "Inbound";
	customCfg.railName = "Port/Starboard";

	std::vector<std::string> words = getUniqueWords(testMsgs, customCfg);

	auto hasWord = [&words](const std::string& target) {
		return std::find(words.begin(), words.end(), target) != words.end();
	};

	std::vector<std::string> expectedWords = {
		"front", "range", "siding", "4", "outbound", "inbound", "port", "starboard",
		"equipment", "defect", "detector"
	};

	int wordTestPassed = 0;
	int wordTestFailed = 0;

	for (const auto& w : expectedWords) {
		bool present = hasWord(w);
		std::cout << "Check word: \"" << w << "\" -> ";
		if (present) {
			std::cout << ANSI_GREEN << "PASS" << ANSI_RESET << "\n";
			wordTestPassed++;
		} else {
			std::cout << ANSI_RED << "FAIL" << ANSI_RESET << "\n";
			wordTestFailed++;
		}
	}

	// Also verify backwards compatibility overload without cfg
	std::vector<std::string> baseWords = getUniqueWords(testMsgs);
	bool baseHasBuiltin = (std::find(baseWords.begin(), baseWords.end(), "point") != baseWords.end());
	std::cout << "Check base getUniqueWords without cfg -> ";
	if (baseHasBuiltin) {
		std::cout << ANSI_GREEN << "PASS" << ANSI_RESET << "\n";
		wordTestPassed++;
	} else {
		std::cout << ANSI_RED << "FAIL" << ANSI_RESET << "\n";
		wordTestFailed++;
	}

	std::cout << "\nUnique Words Test Summary: "
	          << (wordTestFailed == 0 ? ANSI_GREEN : ANSI_RED)
	          << wordTestPassed << " passed, " << wordTestFailed << " failed."
	          << ANSI_RESET << std::endl;

	if (wordTestFailed > 0) failed++;

	std::cout << "\n========================================" << std::endl;
	std::cout << "RUNNING TOO SLOW IN EXIT MSG TESTS      " << std::endl;
	std::cout << "========================================" << std::endl;

	int tooSlowPassed = 0;
	int tooSlowFailed = 0;

	auto assertTooSlow = [&](bool condition, const std::string& desc, const std::string& actual, const std::string& expected) {
		std::cout << desc << " -> ";
		if (condition) {
			std::cout << ANSI_GREEN << "PASS" << ANSI_RESET << "\n";
			tooSlowPassed++;
		} else {
			std::cout << ANSI_RED << "FAIL" << ANSI_RESET << "\n";
			std::cout << "  Expected: \"" << expected << "\"\n";
			std::cout << "  Actual  : \"" << actual << "\"\n";
			tooSlowFailed++;
		}
	};

	MessageBundle bundle;
	bundle.tooSlowMsg = "train 2 slow";
	bundle.tooSlowDisplayMsg = "TRAIN TOO SLOW";

	DataBundle testData{};
	testData.speed = 45;
	testData.tooSlow = false;

	// 1. Normal speed tests (data.tooSlow = false)
	{
		std::string out;
		transformMessage("#tooslow[train speed #speed]", out, cfg, testData, 0, true, &bundle);
		assertTooSlow(out == "train speed 4 5", "#tooslow fallback voice", out, "train speed 4 5");

		transformMessage("#tooslow[train speed #speed]", out, cfg, testData, 0, false, &bundle);
		assertTooSlow(out == "train speed 45", "#tooslow fallback display", out, "train speed 45");

		transformMessage("#tooslow[NO DEFECTS]", out, cfg, testData, 0, false, &bundle);
		assertTooSlow(out == "NO DEFECTS", "#tooslow fallback display NO DEFECTS", out, "NO DEFECTS");

		transformMessage("#tooslow", out, cfg, testData, 0, true, &bundle);
		assertTooSlow(out.empty(), "#tooslow without fallback returns empty when not slow", out, "");
	}

	// 2. Too slow tests (data.tooSlow = true)
	{
		testData.tooSlow = true;
		std::string out;
		transformMessage("#tooslow[train speed #speed]", out, cfg, testData, 0, true, &bundle);
		assertTooSlow(out == "train 2 slow", "#tooslow voice when slow", out, "train 2 slow");

		transformMessage("#tooslow", out, cfg, testData, 0, true, &bundle);
		assertTooSlow(out == "train 2 slow", "#tooslow voice without brackets when slow", out, "train 2 slow");

		transformMessage("#tooslow[NO DEFECTS]", out, cfg, testData, 0, false, &bundle);
		assertTooSlow(out == "TRAIN TOO SLOW", "#tooslow display when slow", out, "TRAIN TOO SLOW");

		// Custom too slow messages
		bundle.tooSlowMsg = "caution slow speed";
		bundle.tooSlowDisplayMsg = "SLOW SPEED";
		transformMessage("#tooslow[train speed #speed]", out, cfg, testData, 0, true, &bundle);
		assertTooSlow(out == "caution slow speed", "custom tooSlowMsg", out, "caution slow speed");

		transformMessage("#tooslow[NO DEFECTS]", out, cfg, testData, 0, false, &bundle);
		assertTooSlow(out == "SLOW SPEED", "custom tooSlowDisplayMsg", out, "SLOW SPEED");
	}

	// 3. Default messages generation tests
	{
		DetectorConfiguration defaultCfg{};
		defaultCfg.speedEnable = true;
		defaultCfg.axleEnable = true;
		defaultCfg.trackNameEnable = true;
		defaultCfg.trackName[0] = "Main 1";

		// A: tooSlowInExitMsg = false
		defaultCfg.tooSlowInExitMsg = false;
		MessageBundle msgsFalse;
		setDefaultMessages(msgsFalse, defaultCfg);

		assertTooSlow(msgsFalse.exitCleanMsg.find("train speed #speed") != std::string::npos,
		              "exitCleanMsg has train speed #speed when tooSlowInExitMsg=false", msgsFalse.exitCleanMsg, "contains train speed #speed");
		assertTooSlow(msgsFalse.exitCleanMsg.find("#tooslow") == std::string::npos,
		              "exitCleanMsg has no #tooslow when tooSlowInExitMsg=false", msgsFalse.exitCleanMsg, "no #tooslow");
		assertTooSlow(msgsFalse.exitCleanDisplayMsg.find("\\NO DEFECTS\\") != std::string::npos,
		              "exitCleanDisplayMsg has \\NO DEFECTS\\ when tooSlowInExitMsg=false", msgsFalse.exitCleanDisplayMsg, "contains \\NO DEFECTS\\");
		assertTooSlow(msgsFalse.exitCleanDisplayMsg.find("#tooslow") == std::string::npos,
		              "exitCleanDisplayMsg has no #tooslow when tooSlowInExitMsg=false", msgsFalse.exitCleanDisplayMsg, "no #tooslow");
		assertTooSlow(msgsFalse.tooSlowMsg.find("Equipment Defect Detector") != std::string::npos,
		              "tooSlowMsg has full header when tooSlowInExitMsg=false", msgsFalse.tooSlowMsg, "contains Equipment Defect Detector");
		assertTooSlow(msgsFalse.tooSlowMsg.find("speed") == std::string::npos,
		              "tooSlowMsg omits speed in spoken message", msgsFalse.tooSlowMsg, "no speed");
		assertTooSlow(msgsFalse.tooSlowDisplayMsg.find("AXLES") == std::string::npos,
		              "standalone tooSlowDisplayMsg omits axles", msgsFalse.tooSlowDisplayMsg, "no AXLES");
		assertTooSlow(msgsFalse.tooSlowDisplayMsg.find("SPEED:#speed:3") != std::string::npos,
		              "standalone tooSlowDisplayMsg retains speed on display", msgsFalse.tooSlowDisplayMsg, "contains SPEED:#speed:3");

		// B: tooSlowInExitMsg = true
		defaultCfg.tooSlowInExitMsg = true;
		MessageBundle msgsTrue;
		setDefaultMessages(msgsTrue, defaultCfg);

		assertTooSlow(msgsTrue.exitCleanMsg.find("#tooslow[train speed #speed]") != std::string::npos,
		              "exitCleanMsg has #tooslow[train speed #speed] when tooSlowInExitMsg=true", msgsTrue.exitCleanMsg, "contains #tooslow[train speed #speed]");
		assertTooSlow(msgsTrue.exitCleanDisplayMsg.find("#tooslow[NO DEFECTS]") != std::string::npos,
		              "exitCleanDisplayMsg has #tooslow[NO DEFECTS] when tooSlowInExitMsg=true", msgsTrue.exitCleanDisplayMsg, "contains #tooslow[NO DEFECTS]");
		assertTooSlow(msgsTrue.exitDefectDisplayMsg.find("#tooslow[DEFECT DETECTED!]") != std::string::npos,
		              "exitDefectDisplayMsg has #tooslow[DEFECT DETECTED!] when tooSlowInExitMsg=true", msgsTrue.exitDefectDisplayMsg, "contains #tooslow[DEFECT DETECTED!]");
		assertTooSlow(msgsTrue.tooSlowMsg == "train 2 slow",
		              "tooSlowMsg is compact when tooSlowInExitMsg=true", msgsTrue.tooSlowMsg, "train 2 slow");
		assertTooSlow(msgsTrue.tooSlowDisplayMsg == "TRAIN TOO SLOW",
		              "tooSlowDisplayMsg is compact when tooSlowInExitMsg=true", msgsTrue.tooSlowDisplayMsg, "TRAIN TOO SLOW");

		// Full transform of exitCleanMsg and exitCleanDisplayMsg:
		DataBundle runData{};
		runData.totalAxles = 100;
		runData.speed = 50;

		// When normal speed:
		runData.tooSlow = false;
		std::string spokenOut, displayOut;
		transformMessage(msgsTrue.exitCleanMsg, spokenOut, defaultCfg, runData, 0, true, &msgsTrue);
		transformMessage(msgsTrue.exitCleanDisplayMsg, displayOut, defaultCfg, runData, 0, false, &msgsTrue);
		assertTooSlow(spokenOut.find("train speed 5 0") != std::string::npos,
		              "spoken exitCleanMsg expands speed when normal", spokenOut, "contains train speed 5 0");
		assertTooSlow(displayOut.find("NO DEFECTS") != std::string::npos,
		              "display exitCleanDisplayMsg expands NO DEFECTS when normal", displayOut, "contains NO DEFECTS");

		// When too slow:
		runData.tooSlow = true;
		transformMessage(msgsTrue.exitCleanMsg, spokenOut, defaultCfg, runData, 0, true, &msgsTrue);
		transformMessage(msgsTrue.exitCleanDisplayMsg, displayOut, defaultCfg, runData, 0, false, &msgsTrue);
		assertTooSlow(spokenOut.find("train 2 slow") != std::string::npos,
		              "spoken exitCleanMsg expands train 2 slow when slow", spokenOut, "contains train 2 slow");
		assertTooSlow(spokenOut.find("speed") == std::string::npos,
		              "spoken exitCleanMsg omits speed when slow", spokenOut, "no speed");
		assertTooSlow(displayOut.find("TRAIN TOO SLOW") != std::string::npos,
		              "display exitCleanDisplayMsg expands TRAIN TOO SLOW when slow", displayOut, "contains TRAIN TOO SLOW");
		assertTooSlow(displayOut.find("NO DEFECTS") == std::string::npos,
		              "display exitCleanDisplayMsg omits NO DEFECTS when slow", displayOut, "no NO DEFECTS");

		// C: speedEnable = false with tooSlowInExitMsg = true adds #tooslow without speed reporting
		defaultCfg.speedEnable = false;
		defaultCfg.tooSlowInExitMsg = true;
		MessageBundle msgsNoSpeedSlowEn;
		setDefaultMessages(msgsNoSpeedSlowEn, defaultCfg);
		assertTooSlow(msgsNoSpeedSlowEn.exitCleanMsg.find("#tooslow") != std::string::npos,
		              "exitCleanMsg has #tooslow when speedEnable=false and tooSlowInExitMsg=true", msgsNoSpeedSlowEn.exitCleanMsg, "contains #tooslow");
		assertTooSlow(msgsNoSpeedSlowEn.exitCleanMsg.find("speed") == std::string::npos,
		              "exitCleanMsg has no speed when speedEnable=false and tooSlowInExitMsg=true", msgsNoSpeedSlowEn.exitCleanMsg, "no speed");

		// When normal speed and speedEnable = false: #tooslow expands to empty
		runData.tooSlow = false;
		transformMessage(msgsNoSpeedSlowEn.exitCleanMsg, spokenOut, defaultCfg, runData, 0, true, &msgsNoSpeedSlowEn);
		assertTooSlow(spokenOut.find("train 2 slow") == std::string::npos && spokenOut.find("speed") == std::string::npos,
		              "spoken exitCleanMsg omits both slow and speed when normal", spokenOut, "no slow or speed");

		// When too slow and speedEnable = false: #tooslow expands to too slow message without speed
		runData.tooSlow = true;
		transformMessage(msgsNoSpeedSlowEn.exitCleanMsg, spokenOut, defaultCfg, runData, 0, true, &msgsNoSpeedSlowEn);
		assertTooSlow(spokenOut.find("train 2 slow") != std::string::npos && spokenOut.find("speed") == std::string::npos,
		              "spoken exitCleanMsg expands train 2 slow without speed", spokenOut, "contains train 2 slow, no speed");

		// D: speedEnable = false and tooSlowInExitMsg = false has neither speed nor #tooslow
		defaultCfg.tooSlowInExitMsg = false;
		MessageBundle msgsNoSpeedNoSlow;
		setDefaultMessages(msgsNoSpeedNoSlow, defaultCfg);
		assertTooSlow(msgsNoSpeedNoSlow.exitCleanMsg.find("#tooslow") == std::string::npos,
		              "exitCleanMsg has no #tooslow when speedEnable=false and tooSlowInExitMsg=false", msgsNoSpeedNoSlow.exitCleanMsg, "no #tooslow");
		assertTooSlow(msgsNoSpeedNoSlow.exitCleanMsg.find("speed") == std::string::npos,
		              "exitCleanMsg has no speed when speedEnable=false and tooSlowInExitMsg=false", msgsNoSpeedNoSlow.exitCleanMsg, "no speed");
	}

	std::cout << "\nToo Slow In Exit Msg Test Summary: "
	          << (tooSlowFailed == 0 ? ANSI_GREEN : ANSI_RED)
	          << tooSlowPassed << " passed, " << tooSlowFailed << " failed."
	          << ANSI_RESET << std::endl;

	if (tooSlowFailed > 0) failed++;

	std::cout << "\n========================================" << std::endl;
	std::cout << "RUNNING TRAIN LENGTH TESTS              " << std::endl;
	std::cout << "========================================" << std::endl;

	int lengthPassed = 0;
	int lengthFailed = 0;

	auto assertLength = [&](bool condition, const std::string& desc, const std::string& actual, const std::string& expected) {
		std::cout << desc << " -> ";
		if (condition) {
			std::cout << ANSI_GREEN << "PASS" << ANSI_RESET << "\n";
			lengthPassed++;
		} else {
			std::cout << ANSI_RED << "FAIL" << ANSI_RESET << "\n";
			std::cout << "  Expected: \"" << expected << "\"\n";
			std::cout << "  Actual  : \"" << actual << "\"\n";
			lengthFailed++;
		}
	};

	// Verify all 8 combinations of (axleEnable, speedEnable, lengthEnable) for 3rd LCD line
	struct DispCombo {
		bool axle;
		bool speed;
		bool length;
		std::string expectedLine3;
	};
	const std::vector<DispCombo> dispCombos = {
		{ false, false, false, "" },
		{ true,  false, false, "AXLES:#axles:3" },
		{ false, true,  false, "SPEED:#speed:3" },
		{ false, false, true,  "LENGTH:#length:5" },
		{ true,  true,  false, "AXLES:#axles:3  SPEED:#speed:3" },
		{ true,  false, true,  "AXLES:#axles:3  LEN:#length:5" },
		{ false, true,  true,  "SPEED:#speed:3  LEN:#length:5" },
		{ true,  true,  true,  "A:#axles:-3 S:#speed:-3 L:#length:-5" },
	};

	for (const auto& c : dispCombos) {
		DetectorConfiguration dcfg{};
		dcfg.trackNameEnable = true;
		dcfg.trackName[0] = "Track 1";
		dcfg.axleEnable = c.axle;
		dcfg.speedEnable = c.speed;
		dcfg.lengthEnable = c.length;
		MessageBundle mb;
		setDefaultMessages(mb, dcfg);
		std::string expectedDisp = "#track\\NO DEFECTS\\" + c.expectedLine3;
		std::string desc = std::string("Display combo (A=") + (c.axle ? "1" : "0") +
		                   ",S=" + (c.speed ? "1" : "0") + ",L=" + (c.length ? "1" : "0") + ")";
		assertLength(mb.exitCleanDisplayMsg == expectedDisp, desc, mb.exitCleanDisplayMsg, expectedDisp);
	}

	// Verify rendered 20-char widths when all 3 are enabled vs 2 enabled
	{
		DetectorConfiguration dcfg{};
		dcfg.trackNameEnable = true;
		dcfg.trackName[0] = "Track 1";
		dcfg.axleEnable = true;
		dcfg.speedEnable = true;
		dcfg.lengthEnable = true;
		MessageBundle mb;
		setDefaultMessages(mb, dcfg);

		DataBundle rd{};
		rd.totalAxles = 124;
		rd.speed = 45;
		rd.length = 5420;

		std::string outDisp;
		transformMessage(mb.exitCleanDisplayMsg, outDisp, dcfg, rd, 0, false, &mb);
		std::string expectedAll3 = "Track 1\nNO DEFECTS\nA:124 S:45  L:5420 ";
		assertLength(outDisp == expectedAll3, "Rendered display with all 3 enabled", outDisp, expectedAll3);

		// Spoken message includes "length #length" after speed
		std::string outSpoken;
		transformMessage(mb.exitCleanMsg, outSpoken, dcfg, rd, 0, true, &mb);
		assertLength(outSpoken.find("total axles 1 2 4 train speed 4 5 length 5 4 2 0") != std::string::npos,
		             "Spoken message order: axles, speed, length", outSpoken,
		             "contains total axles 1 2 4 train speed 4 5 length 5 4 2 0");

		// getUniqueWords includes "length" when lengthEnable = true
		std::vector<std::string> uWords = getUniqueWords(mb, dcfg);
		bool hasLen = (std::find(uWords.begin(), uWords.end(), "length") != uWords.end());
		assertLength(hasLen, "getUniqueWords includes 'length' when enabled", hasLen ? "true" : "false", "true");

		// Suppress length with speed when tooSlowInExitMsg = true
		dcfg.tooSlowInExitMsg = true;
		setDefaultMessages(mb, dcfg);
		assertLength(mb.exitCleanMsg.find("#tooslow[train speed #speed length #length]") != std::string::npos,
		             "tooSlowInExitMsg wraps both speed and length", mb.exitCleanMsg,
		             "contains #tooslow[train speed #speed length #length]");

		rd.tooSlow = false;
		transformMessage(mb.exitCleanMsg, outSpoken, dcfg, rd, 0, true, &mb);
		assertLength(outSpoken.find("train speed 4 5 length 5 4 2 0") != std::string::npos,
		             "tooSlowInExitMsg=true normal speed expands speed and length", outSpoken,
		             "contains train speed 4 5 length 5 4 2 0");

		rd.tooSlow = true;
		transformMessage(mb.exitCleanMsg, outSpoken, dcfg, rd, 0, true, &mb);
		assertLength(outSpoken.find("train 2 slow") != std::string::npos &&
		             outSpoken.find("speed") == std::string::npos &&
		             outSpoken.find("length") == std::string::npos,
		             "tooSlowInExitMsg=true when slow suppresses both speed and length", outSpoken,
		             "contains train 2 slow, no speed, no length");

		// Speed disabled, length enabled, tooSlowInExitMsg = true
		dcfg.speedEnable = false;
		setDefaultMessages(mb, dcfg);
		assertLength(mb.exitCleanMsg.find("#tooslow[length #length]") != std::string::npos,
		             "tooSlowInExitMsg wraps length alone when speed disabled", mb.exitCleanMsg,
		             "contains #tooslow[length #length]");

		rd.tooSlow = true;
		transformMessage(mb.exitCleanMsg, outSpoken, dcfg, rd, 0, true, &mb);
		assertLength(outSpoken.find("train 2 slow") != std::string::npos &&
		             outSpoken.find("length") == std::string::npos,
		             "tooSlowInExitMsg=true when slow suppresses length alone", outSpoken,
		             "contains train 2 slow, no length");

		// Verify updateMessages() sorts defects by descending axleRate
		DetectorConfiguration sortCfg{};
		sortCfg.defectHotJournalEnable = true;
		sortCfg.defectHotJournalAxleRate = 100;
		sortCfg.defectHotWheelEnable = true;
		sortCfg.defectHotWheelAxleRate = 500;
		sortCfg.defectDraggingEquipmentEnable = true;
		sortCfg.defectDraggingEquipmentAxleRate = 250;
		MessageBundle sortBundle;
		updateMessages(sortBundle, sortCfg);
		bool sortedDesc = (sortBundle.defects.size() == 3 &&
		                   sortBundle.defects[0].axleRate == 500 &&
		                   sortBundle.defects[1].axleRate == 250 &&
		                   sortBundle.defects[2].axleRate == 100);
		assertLength(sortedDesc, "updateMessages() sorts defects by descending axleRate",
		             sortedDesc ? "500,250,100" : "unsorted", "500,250,100");

		// Verify #temp rounding for negative and positive temperatures
		auto* tempMgr = TemperatureManager::getInstance();
		std::string tempOut;
		tempMgr->setMockTemperature(-10.8);
		transformMessage("#temp", tempOut, dcfg, rd, 0, false, &mb);
		assertLength(tempOut == "-11", "#temp display rounds -10.8 to -11", tempOut, "-11");
		transformMessage("#temp", tempOut, dcfg, rd, 0, true, &mb);
		assertLength(tempOut == "- 1 1", "#temp spoken rounds -10.8 to - 1 1", tempOut, "- 1 1");

		tempMgr->setMockTemperature(-0.8);
		transformMessage("#temp", tempOut, dcfg, rd, 0, false, &mb);
		assertLength(tempOut == "-1", "#temp display rounds -0.8 to -1", tempOut, "-1");

		tempMgr->setMockTemperature(72.6);
		transformMessage("#temp", tempOut, dcfg, rd, 0, false, &mb);
		assertLength(tempOut == "73", "#temp display rounds 72.6 to 73", tempOut, "73");

		tempMgr->setMockTemperature(72.0);

		// Verify updateMessages() preserves external integrityTrainRate override when no custom messages exist
		DetectorConfiguration intgCfg{};
		intgCfg.defectIntegrityTrainRate = 100;
		intgCfg.externalMessagesPresent = false;
		intgCfg.externalIntegrityTrainRatePresent = true;
		MessageBundle intgBundle;
		intgBundle.integrityTrainRate = 5;
		updateMessages(intgBundle, intgCfg);
		assertLength(intgBundle.integrityTrainRate == 5,
		             "updateMessages() preserves external integrityTrainRate when no custom messages",
		             std::to_string(intgBundle.integrityTrainRate), "5");

		intgCfg.externalIntegrityTrainRatePresent = false;
		updateMessages(intgBundle, intgCfg);
		assertLength(intgBundle.integrityTrainRate == 100,
		             "updateMessages() applies NVS defectIntegrityTrainRate when not overridden",
		             std::to_string(intgBundle.integrityTrainRate), "100");

		// Verify setDefaultMessages() safely handles out-of-range ordinalTypeId
		DetectorConfiguration ordCfg{};
		ordCfg.ordinalTypeId = 99;
		ordCfg.defectHotJournalEnable = true;
		ordCfg.defectHotWheelEnable = true;
		ordCfg.defectHighImpactWheelEnable = true;
		ordCfg.defectDraggingEquipmentEnable = true;
		ordCfg.defectHighLoadEnable = true;
		ordCfg.defectWideLoadEnable = true;
		MessageBundle ordBundle;
		setDefaultMessages(ordBundle, ordCfg);
		assertLength(ordBundle.defects.size() == 6 &&
		             ordBundle.defects[0].detailMsg == " hot journal ",
		             "setDefaultMessages() clamps out-of-range ordinalTypeId safely",
		             ordBundle.defects.empty() ? "<empty>" : ordBundle.defects[0].detailMsg,
		             " hot journal ");

		// Verify #milepost rounding and scaling edge cases (346.4, 346.5, 0.0, 9999.9)
		DetectorConfiguration mpCfg{};
		std::string mpOut;
		mpCfg.milepost = 3464;
		transformMessage("#milepost:4.0", mpOut, mpCfg, rd, 0, false, &mb);
		assertLength(mpOut == " 346", "#milepost:4.0 rounds 346.4 down to ' 346'", mpOut, " 346");

		mpCfg.milepost = 3465;
		transformMessage("#milepost:4.0", mpOut, mpCfg, rd, 0, false, &mb);
		assertLength(mpOut == " 347", "#milepost:4.0 rounds 346.5 half-up to ' 347'", mpOut, " 347");

		mpCfg.milepost = 0;
		transformMessage("#milepost:3.2", mpOut, mpCfg, rd, 0, false, &mb);
		assertLength(mpOut == "  0.00", "#milepost:3.2 formats 0.0 as '  0.00'", mpOut, "  0.00");

		mpCfg.milepost = 99999;
		transformMessage("#milepost:4.0", mpOut, mpCfg, rd, 0, false, &mb);
		assertLength(mpOut == "10000", "#milepost:4.0 rounds 9999.9 to '10000'", mpOut, "10000");

		transformMessage("#milepost:4.2", mpOut, mpCfg, rd, 0, false, &mb);
		assertLength(mpOut == "9999.90", "#milepost:4.2 scales 9999.9 to '9999.90'", mpOut, "9999.90");

		// Audit 1.4: #milepost:W.6 for mileposts >= 2147.5 (21475) should keep all 6 decimal digits
		mpCfg.milepost = 21475;
		transformMessage("#milepost:4.6", mpOut, mpCfg, rd, 0, false, &mb);
		assertLength(mpOut == "2147.500000", "#milepost:4.6 keeps 6 decimal digits for 2147.5", mpOut, "2147.500000");

		mpCfg.milepost = 99999;
		transformMessage("#milepost:4.6", mpOut, mpCfg, rd, 0, false, &mb);
		assertLength(mpOut == "9999.900000", "#milepost:4.6 keeps 6 decimal digits for 9999.9", mpOut, "9999.900000");

		transformMessage("#milepost:0.6", mpOut, mpCfg, rd, 0, true, &mb);
		assertLength(mpOut == "9 9 9 9 . 9 0 0 0 0 0", "#milepost:0.6 spoken keeps 6 decimal digits for 9999.9",
		             mpOut, "9 9 9 9 . 9 0 0 0 0 0");

		transformMessage("#milepost:-6.6", mpOut, mpCfg, rd, 0, false, &mb);
		assertLength(mpOut == "9999.900000  ", "#milepost:-6.6 left-aligns and keeps 6 decimal digits for 9999.9",
		             mpOut, "9999.900000  ");

		// Audit 3.1: #track bounds check, stable_sort on equal axleRate, getUniqueWords #tooslow fallback
		std::string oobTrackOut;
		transformMessage("#track", oobTrackOut, dcfg, rd, 99, false, &mb);
		assertLength(oobTrackOut == "", "#track with out-of-range trackNum returns empty safely", oobTrackOut, "");

		DetectorConfiguration tieCfg{};
		tieCfg.externalMessagesPresent = true;
		MessageBundle tieBundle;
		tieBundle.defects.push_back({"first", "", "", 100});
		tieBundle.defects.push_back({"second", "", "", 100});
		tieBundle.defects.push_back({"third", "", "", 100});
		updateMessages(tieBundle, tieCfg);
		bool preservedOrder = (tieBundle.defects.size() == 3 &&
		                       tieBundle.defects[0].alertMsg == "first" &&
		                       tieBundle.defects[1].alertMsg == "second" &&
		                       tieBundle.defects[2].alertMsg == "third");
		assertLength(preservedOrder, "updateMessages() preserves order of equal-rate defects via stable_sort",
		             preservedOrder ? "first,second,third" : "reordered", "first,second,third");

		DetectorConfiguration slowVocabCfg{};
		MessageBundle slowVocabBundle;
		slowVocabBundle.exitCleanMsg = "#track no defects #tooslow[speed #speed]";
		slowVocabBundle.tooSlowMsg = "";
		std::vector<std::string> slowWords = getUniqueWords(slowVocabBundle, slowVocabCfg);
		bool hasTrain = (std::find(slowWords.begin(), slowWords.end(), "train") != slowWords.end());
		bool hasSlow = (std::find(slowWords.begin(), slowWords.end(), "slow") != slowWords.end());
		assertLength(hasTrain && hasSlow,
		             "getUniqueWords() includes fallback 'train' and 'slow' when #tooslow used with empty tooSlowMsg",
		             std::string("train=") + (hasTrain ? "1" : "0") + ",slow=" + (hasSlow ? "1" : "0"),
		             "train=1,slow=1");

		MessageBundle noSlowTokenBundle;
		noSlowTokenBundle.exitCleanMsg = "#track no defects";
		noSlowTokenBundle.tooSlowMsg = "";
		std::vector<std::string> noSlowWords = getUniqueWords(noSlowTokenBundle, slowVocabCfg);
		bool omitsSlow = (std::find(noSlowWords.begin(), noSlowWords.end(), "slow") == noSlowWords.end());
		assertLength(omitsSlow,
		             "getUniqueWords() omits 'slow' when neither tooSlowMsg nor #tooslow is used",
		             omitsSlow ? "omitted" : "present", "omitted");

		// Verify High Load / Wide Load detailMsg includes "near " when axleEnable=true
		DetectorConfiguration loadCfg{};
		loadCfg.ordinalTypeId = 2; // "#ord alarm"
		loadCfg.axleEnable = true;
		loadCfg.defectHighLoadEnable = true;
		loadCfg.defectWideLoadEnable = true;
		MessageBundle loadBundle;
		setDefaultMessages(loadBundle, loadCfg);
		assertLength(loadBundle.defects.size() == 2 &&
		             loadBundle.defects[0].detailMsg == "#ord alarm high load near Axle #axle" &&
		             loadBundle.defects[1].detailMsg == "#ord alarm wide load near Axle #axle",
		             "High Load & Wide Load detailMsg include 'near' when axleEnable=true",
		             loadBundle.defects.size() == 2 ? (loadBundle.defects[0].detailMsg + " | " + loadBundle.defects[1].detailMsg) : "<bad size>",
		             "#ord alarm high load near Axle #axle | #ord alarm wide load near Axle #axle");

		loadCfg.axleEnable = false;
		setDefaultMessages(loadBundle, loadCfg);
		assertLength(loadBundle.defects.size() == 2 &&
		             loadBundle.defects[0].detailMsg == "#ord alarm high load " &&
		             loadBundle.defects[1].detailMsg == "#ord alarm wide load ",
		             "High Load & Wide Load detailMsg omit 'near' when axleEnable=false",
		             loadBundle.defects.size() == 2 ? (loadBundle.defects[0].detailMsg + " | " + loadBundle.defects[1].detailMsg) : "<bad size>",
		             "#ord alarm high load  | #ord alarm wide load ");

		// Common helper edge cases (3.7): centerString(width <= 0) & intToString(INT32_MIN)
		std::string centeredNeg = centerString("abc", -5);
		assertLength(centeredNeg == "abc",
		             "centerString with negative width returns original string safely",
		             centeredNeg, "abc");
		std::string centeredZero = centerString("abc", 0);
		assertLength(centeredZero == "abc",
		             "centerString with zero width returns original string safely",
		             centeredZero, "abc");
		std::string minIntStr = intToString(INT32_MIN, 1, 0);
		assertLength(minIntStr == "-2147483648",
		             "intToString(INT32_MIN) formats cleanly without signed overflow UB",
		             minIntStr, "-2147483648");

		// Self-referential #tooslow expansion guard (Pass 4 / 4.9): prevent exponential fan-out
		DetectorConfiguration selfSlowCfg{};
		DataBundle selfSlowData{};
		selfSlowData.tooSlow = true;
		MessageBundle selfSlowBundle;
		selfSlowBundle.tooSlowMsg = "slow #tooslow #tooslow #tooslow #tooslow #tooslow";
		std::string selfSlowOut;
		transformMessage("prefix #tooslow suffix", selfSlowOut, selfSlowCfg, selfSlowData, 0, true, &selfSlowBundle);
		assertLength(selfSlowOut == "prefix slow      suffix",
		             "Self-referential #tooslow stops re-expanding inside tooSlowMsg (no exponential fan-out)",
		             selfSlowOut, "prefix slow      suffix");
	}

	std::cout << "\nTrain Length Test Summary: "
	          << (lengthFailed == 0 ? ANSI_GREEN : ANSI_RED)
	          << lengthPassed << " passed, " << lengthFailed << " failed."
	          << ANSI_RESET << std::endl;

	if (lengthFailed > 0) failed++;

	return (failed == 0) ? 0 : 1;
}