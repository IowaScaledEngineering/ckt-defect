#include "menu-factory.h"
#include <vector>
#include <string>

// Include the specific menu implementation headers
#include "src/menu/menu-mgr.h"
#include "menu-custom.h"
#include "audio.h"
#include "axle.h"
#include "temperature.h"

namespace {
// File-scoped non-owning menu references restricted to this translation unit
std::weak_ptr<Menu> refHotJournalRate;
std::weak_ptr<Menu> refHotWheelRate;
std::weak_ptr<Menu> refHighImpactWheelRate;
std::weak_ptr<Menu> refDraggingEquipmentRate;
std::weak_ptr<Menu> refHighLoadRate;
std::weak_ptr<Menu> refWideLoadRate;
std::weak_ptr<Menu> refRandomIntegrityRate;
std::weak_ptr<Menu> refRandomIntegrity;
std::weak_ptr<Menu> refRandomIntegrityEn;
std::weak_ptr<Menu> refMinTemperature;
std::weak_ptr<Menu> refMaxTemperature;

// External Config Hiding References
std::weak_ptr<Menu> refDefects;
std::weak_ptr<Menu> refMessages;
std::weak_ptr<Menu> refEntranceMessage;
std::weak_ptr<Menu> refAlertMessage;
std::weak_ptr<Menu> refExitMessage;
std::weak_ptr<Menu> refTalkDefectOnly;
std::weak_ptr<Menu> refOrdinalType;
std::weak_ptr<Menu> refMaxDefects;
std::weak_ptr<Menu> refMilepostEn;
std::weak_ptr<Menu> refTrackNameEn;
std::weak_ptr<Menu> refAxleEn;
std::weak_ptr<Menu> refSpeedEn;
std::weak_ptr<Menu> refLengthEn;
std::weak_ptr<Menu> refDirectionEn;
std::weak_ptr<Menu> refRailNameEn;
std::weak_ptr<Menu> refTemperatureEn;

std::weak_ptr<Menu> refTrackConfig;
std::weak_ptr<Menu> refTrackNameA;
std::weak_ptr<Menu> refTrackNameB;
std::weak_ptr<Menu> refDirectionName1;
std::weak_ptr<Menu> refDirectionName2;
std::weak_ptr<Menu> refRailName;
std::weak_ptr<Menu> refVocabSelect;

void setMenuVisible(const std::weak_ptr<Menu>& wp, bool visible)
{
	if (auto menu = wp.lock())
	{
		if (visible)
			menu->unhide();
		else
			menu->hide();
	}
}
} // namespace

static void updateAllMenuVisibility(const DetectorConfiguration &cfg)
{
	// Defect Rate Visibilities
	setMenuVisible(refHotJournalRate, cfg.defectHotJournalEnable);
	setMenuVisible(refHotWheelRate, cfg.defectHotWheelEnable);
	setMenuVisible(refHighImpactWheelRate, cfg.defectHighImpactWheelEnable);
	setMenuVisible(refDraggingEquipmentRate, cfg.defectDraggingEquipmentEnable);
	setMenuVisible(refHighLoadRate, cfg.defectHighLoadEnable);
	setMenuVisible(refWideLoadRate, cfg.defectWideLoadEnable);

	setMenuVisible(refRandomIntegrityEn, !cfg.externalIntegrityEnablePresent);
	setMenuVisible(refRandomIntegrityRate, cfg.defectIntegrityEnable && !cfg.externalIntegrityTrainRatePresent);

	bool integrityHidden = cfg.externalIntegrityEnablePresent && (cfg.externalIntegrityTrainRatePresent || !cfg.defectIntegrityEnable);
	setMenuVisible(refRandomIntegrity, !integrityHidden);

	setMenuVisible(refMaxDefects, !cfg.externalMaxDefectsPresent);

	// Exit Message Sub-Menu: hide when all its children are overridden
	bool exitHidden = cfg.externalMessagesPresent && cfg.externalMaxDefectsPresent;
	setMenuVisible(refExitMessage, !exitHidden);

	// Messages Root Menu: hide when all of its children are overridden
	setMenuVisible(refMessages, !(cfg.externalMessagesPresent && exitHidden && integrityHidden));

	// External Message Overrides: Hide message and defect editing menus
	bool showBuiltInMessages = !cfg.externalMessagesPresent;
	setMenuVisible(refDefects, showBuiltInMessages);
	setMenuVisible(refEntranceMessage, showBuiltInMessages);
	setMenuVisible(refAlertMessage, showBuiltInMessages);
	setMenuVisible(refTalkDefectOnly, showBuiltInMessages);
	setMenuVisible(refOrdinalType, showBuiltInMessages);

	setMenuVisible(refMilepostEn, showBuiltInMessages);
	setMenuVisible(refTrackNameEn, showBuiltInMessages);
	setMenuVisible(refAxleEn, showBuiltInMessages);
	setMenuVisible(refSpeedEn, showBuiltInMessages);
	setMenuVisible(refLengthEn, showBuiltInMessages);
	setMenuVisible(refDirectionEn, showBuiltInMessages);
	setMenuVisible(refRailNameEn, showBuiltInMessages);
	setMenuVisible(refTemperatureEn, showBuiltInMessages);

	// Hardware Names Overrides
	setMenuVisible(refTrackConfig, !(cfg.externalTrackNamePresent[0] && cfg.externalTrackNamePresent[1]));
	setMenuVisible(refTrackNameA, !cfg.externalTrackNamePresent[0]);
	setMenuVisible(refTrackNameB, !cfg.externalTrackNamePresent[1]);
	setMenuVisible(refDirectionName1, !cfg.externalDirection1NamePresent);
	setMenuVisible(refDirectionName2, !cfg.externalDirection2NamePresent);
	setMenuVisible(refRailName, !cfg.externalRailNamePresent);
	setMenuVisible(refVocabSelect, !cfg.externalVocabSelectedPresent);

	// Simulated Temperature Bounds Visibilities
	setMenuVisible(refMinTemperature, !cfg.temperatureReal);
	setMenuVisible(refMaxTemperature, !cfg.temperatureReal);
}

std::shared_ptr<Menu> createAppMenu(DetectorConfiguration &cfg, DisplayLcd *lcd, DataBundle* data, MessageBundle &trackMessages, const std::array<DetectorStateMachine, 2> &detectorStateMachines)
{
	// Create the root home menu and main branch
	auto home = std::make_shared<MenuHome>("Home", cfg, data);
	auto mainSel = std::make_shared<MenuListSelector>("Main");
	home->addChild(mainSel);

	// Milepost
	auto menuMilepost = std::make_shared<MenuDigitThumbwheel>(
		"Milepost",
		&cfg.milepost,
		false,
		4,
		1,
		true,
		[&cfg]() { saveConfiguration(&cfg); }
	);

	// Track
	auto menuTrackConfig = std::make_shared<MenuListSelector>("Track");
	auto menuTrackNameA = std::make_shared<MenuOptionSelector>(
		"Track A Name", 
		&cfg.trackNameId[0],
		false,
		trackNames,
		[&cfg]() { saveConfiguration(&cfg); updateTrackNames(&cfg); }
	);

	auto menuTrackNameB = std::make_shared<MenuOptionSelector>(
		"Track B Name", 
		&cfg.trackNameId[1],
		false,
		trackNames,
		[&cfg]() { saveConfiguration(&cfg); updateTrackNames(&cfg); }
	);
	
	// Axle
	auto menuAxleConfig = std::make_shared<MenuListSelector>("Axles");
	auto menuEntranceAxles = std::make_shared<MenuNumberDial>(
		"Entrance Axles",
		&cfg.entranceAxles,
		false,
		ENTRANCE_AXLES_MIN,
		ENTRANCE_AXLES_MAX,
		1,
		"",
		[&cfg]() { saveConfiguration(&cfg); }
	);
	auto menuMinAxles = std::make_shared<MenuNumberDial>(
		"Minimum Axles",
		&cfg.minAxles,
		false,
		MIN_AXLES_MIN,
		MIN_AXLES_MAX,
		1,
		"",
		[&cfg]() { saveConfiguration(&cfg); }
	);

	// Speed
	auto menuSpeedConfig = std::make_shared<MenuListSelector>("Speed");
	auto menuSpeedType = std::make_shared<MenuBoolSelector>(
		"Enter/Exit",
		&cfg.speedTypeEnter,
		false, 
		"Entrance Speed", "ENTR",
		"Exit Speed", "EXIT", 
		[&cfg]() { saveConfiguration(&cfg); }
	);
	auto menuMinSpeed = std::make_shared<MenuNumberDial>(
		"Minimum Speed",
		&cfg.minSpeed,
		false,
		MIN_SPEED_MIN,
		MIN_SPEED_MAX,
		1,
		cfg.speedUnitsMph ? "mph" : "kph",
		[&cfg]() { saveConfiguration(&cfg); }
	);
	auto menuSpeedUnits = std::make_shared<MenuBoolSelector>(
		"Units",
		&cfg.speedUnitsMph,
		false, 
		"Miles/Hour", "MPH",
		"Kilometers/Hour", "KPH", 
		[&cfg, minSpeedWeak = std::weak_ptr<MenuNumberDial>(menuMinSpeed)]() {
			saveConfiguration(&cfg);
			if (auto m = minSpeedWeak.lock()) m->setUnits(cfg.speedUnitsMph ? "mph" : "kph");
		}
	);
	auto menuSpeedScale = std::make_shared<MenuDigitThumbwheel>(
		"Speed Scale",
		&cfg.speedScale,
		false,
		3,
		1,
		true,
		[&cfg]() { saveConfiguration(&cfg); }
	);
	auto menuTooSlowInExitMsg = std::make_shared<MenuBoolSelector>(
		"Too Slow Reporting",
		&cfg.tooSlowInExitMsg,
		false,
		"Exit Message", "EXIT",
		"Standalone", "STND",
		[&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); }
	);

	// Direction
	auto menuDirectionConfig = std::make_shared<MenuListSelector>("Direction");
	auto menuDirectionName1 = std::make_shared<MenuOptionSelector>(
		"Direction 1 Name", 
		&cfg.direction1NameId,
		false,
		directionNames,
		[&cfg]() { saveConfiguration(&cfg); updateDirectionNames(&cfg); }
	);
	auto menuDirectionName2 = std::make_shared<MenuOptionSelector>(
		"Direction 2 Name", 
		&cfg.direction2NameId,
		false,
		directionNames,
		[&cfg]() { saveConfiguration(&cfg); updateDirectionNames(&cfg); }
	);
	auto menuTriggerDir1 = std::make_shared<MenuBoolSelector>(
		"Trigger Dir 1 Only",
		&cfg.triggerDirection1Only,
		false,
		"On", "ON",
		"Off", "OFF"
	);
	auto menuTriggerDir2 = std::make_shared<MenuBoolSelector>(
		"Trigger Dir 2 Only",
		&cfg.triggerDirection2Only,
		false,
		"On", "ON",
		"Off", "OFF"
	);

	// Rail Name
	auto menuRailName = std::make_shared<MenuOptionSelector>(
		"Rail Names", 
		&cfg.railNameId,
		false,
		railNames,
		[&cfg]() { saveConfiguration(&cfg); updateRailNames(&cfg); }
	);

	// Temperature
	auto menuTemperatureConfig = std::make_shared<MenuListSelector>("Temperature");
	auto menuTemperatureType = std::make_shared<MenuBoolSelector>(
		"Real/Simulated",
		&cfg.temperatureReal,
		false, 
		"Real", "REAL",
		"Simulated", "SIM",
		[&cfg]() {
			saveConfiguration(&cfg);
			updateAllMenuVisibility(cfg);
			if (auto* tempMgr = TemperatureManager::getInstance()) tempMgr->reprime();
		}
	);
	std::string degF("\xDF" "F", 2);
	std::string degC("\xDF" "C", 2);
	auto menuMinTemperature = std::make_shared<MenuNumberDial>(
		"Minimum Temp",
		[&cfg]() -> int32_t { return getMinTemperature(&cfg); },
		[&cfg](int32_t val) { setMinTemperature(&cfg, static_cast<int16_t>(val)); },
		false,
		TEMPERATURE_MIN,
		TEMPERATURE_MAX,
		1,
		cfg.temperatureUnitsF ? degF : degC,
		[&cfg]() {
			saveConfiguration(&cfg);
			if (auto* tempMgr = TemperatureManager::getInstance()) tempMgr->reprime();
		}
	);
	auto menuMaxTemperature = std::make_shared<MenuNumberDial>(
		"Maximum Temp",
		[&cfg]() -> int32_t { return getMaxTemperature(&cfg); },
		[&cfg](int32_t val) { setMaxTemperature(&cfg, static_cast<int16_t>(val)); },
		false,
		TEMPERATURE_MIN,
		TEMPERATURE_MAX,
		1,
		cfg.temperatureUnitsF ? degF : degC,
		[&cfg]() {
			saveConfiguration(&cfg);
			if (auto* tempMgr = TemperatureManager::getInstance()) tempMgr->reprime();
		}
	);
	auto menuTemperatureUnits = std::make_shared<MenuBoolSelector>(
		"Units",
		&cfg.temperatureUnitsF,
		false, 
		"Fahrenheit", degF,
		"Celsius", degC, 
		[&cfg, degF, degC,
		 minTempWeak = std::weak_ptr<MenuNumberDial>(menuMinTemperature),
		 maxTempWeak = std::weak_ptr<MenuNumberDial>(menuMaxTemperature)]() {
			saveConfiguration(&cfg);
			if (auto m = minTempWeak.lock()) m->setUnits(cfg.temperatureUnitsF ? degF : degC);
			if (auto m = maxTempWeak.lock()) m->setUnits(cfg.temperatureUnitsF ? degF : degC);
		}
	);

	// Defect
	auto menuDefects = std::make_shared<MenuListSelector>("Defects");

	// Hot Journal
	auto menuHotJournal = std::make_shared<MenuListSelector>("Hot Journal");
	auto menuHotJournalEn = std::make_shared<MenuBoolSelector>(
		"Hot Journal Enable",
		&cfg.defectHotJournalEnable,
		false,
		"On", "ON",
		"Off", "OFF"
	);
	auto menuHotJournalRate = std::make_shared<MenuDigitThumbwheel>(
		"Axle Rate",
		&cfg.defectHotJournalAxleRate,
		false,
		6,
		0,
		true,
		[&cfg, &trackMessages]() {
			if (cfg.defectHotJournalAxleRate == 0) {
				cfg.defectHotJournalAxleRate = 1;
			}
			saveConfiguration(&cfg);
			updateMessages(trackMessages, cfg);
		}
	);

	// Hot Wheel
	auto menuHotWheel = std::make_shared<MenuListSelector>("Hot Wheel");
	auto menuHotWheelEn = std::make_shared<MenuBoolSelector>(
		"Hot Wheel Enable",
		&cfg.defectHotWheelEnable,
		false,
		"On", "ON",
		"Off", "OFF"
	);
	auto menuHotWheelRate = std::make_shared<MenuDigitThumbwheel>(
		"Axle Rate",
		&cfg.defectHotWheelAxleRate,
		false,
		6,
		0,
		true,
		[&cfg, &trackMessages]() {
			if (cfg.defectHotWheelAxleRate == 0) {
				cfg.defectHotWheelAxleRate = 1;
			}
			saveConfiguration(&cfg);
			updateMessages(trackMessages, cfg);
		}
	);

	// High Impact Wheel
	auto menuHighImpactWheel = std::make_shared<MenuListSelector>("High Impact Wheel");
	auto menuHighImpactWheelEn = std::make_shared<MenuBoolSelector>(
		"High Impact Enable",
		&cfg.defectHighImpactWheelEnable,
		false,
		"On", "ON",
		"Off", "OFF"
	);
	auto menuHighImpactWheelRate = std::make_shared<MenuDigitThumbwheel>(
		"Axle Rate",
		&cfg.defectHighImpactWheelAxleRate,
		false,
		6,
		0,
		true,
		[&cfg, &trackMessages]() {
			if (cfg.defectHighImpactWheelAxleRate == 0) {
				cfg.defectHighImpactWheelAxleRate = 1;
			}
			saveConfiguration(&cfg);
			updateMessages(trackMessages, cfg);
		}
	);

	// Dragging Equipment
	auto menuDraggingEquipment = std::make_shared<MenuListSelector>("Dragging Equip");
	auto menuDraggingEquipmentEn = std::make_shared<MenuBoolSelector>(
		"Drag Equip Enable",
		&cfg.defectDraggingEquipmentEnable,
		false,
		"On", "ON",
		"Off", "OFF"
	);
	auto menuDraggingEquipmentRate = std::make_shared<MenuDigitThumbwheel>(
		"Axle Rate",
		&cfg.defectDraggingEquipmentAxleRate,
		false,
		6,
		0,
		true,
		[&cfg, &trackMessages]() {
			if (cfg.defectDraggingEquipmentAxleRate == 0) {
				cfg.defectDraggingEquipmentAxleRate = 1;
			}
			saveConfiguration(&cfg);
			updateMessages(trackMessages, cfg);
		}
	);

	// High Load
	auto menuHighLoad = std::make_shared<MenuListSelector>("High Load");
	auto menuHighLoadEn = std::make_shared<MenuBoolSelector>(
		"High Load Enable",
		&cfg.defectHighLoadEnable,
		false,
		"On", "ON",
		"Off", "OFF"
	);
	auto menuHighLoadRate = std::make_shared<MenuDigitThumbwheel>(
		"Axle Rate",
		&cfg.defectHighLoadAxleRate,
		false,
		6,
		0,
		true,
		[&cfg, &trackMessages]() {
			if (cfg.defectHighLoadAxleRate == 0) {
				cfg.defectHighLoadAxleRate = 1;
			}
			saveConfiguration(&cfg);
			updateMessages(trackMessages, cfg);
		}
	);

	// Wide Load
	auto menuWideLoad = std::make_shared<MenuListSelector>("Wide Load");
	auto menuWideLoadEn = std::make_shared<MenuBoolSelector>(
		"Wide Load Enable",
		&cfg.defectWideLoadEnable,
		false,
		"On", "ON",
		"Off", "OFF"
	);
	auto menuWideLoadRate = std::make_shared<MenuDigitThumbwheel>(
		"Axle Rate",
		&cfg.defectWideLoadAxleRate,
		false,
		6,
		0,
		true,
		[&cfg, &trackMessages]() {
			if (cfg.defectWideLoadAxleRate == 0) {
				cfg.defectWideLoadAxleRate = 1;
			}
			saveConfiguration(&cfg);
			updateMessages(trackMessages, cfg);
		}
	);

	// Messages
	auto menuMessages = std::make_shared<MenuListSelector>("Messages");
	auto menuEntranceMessage = std::make_shared<MenuBoolSelector>(
		"Entrance Message",
		&cfg.entranceMessageEnable,
		false, 
		"On", "ON", 
		"Off", "OFF"
	);
	auto menuAlertMessage = std::make_shared<MenuBoolSelector>(
		"Live Defect Msgs",
		&cfg.alertMessageEnable,
		false, 
		"On", "ON", 
		"Off", "OFF"
	);

	// Exit Message
	auto menuExitMessage = std::make_shared<MenuListSelector>("Exit Message");
	auto menuTalkDefectOnly = std::make_shared<MenuBoolSelector>(
		"Talk Defect Only",
		&cfg.talkOnDefectOnly,
		false, 
		"On", "ON", 
		"Off", "OFF"
	);

	auto menuMaxDefects = std::make_shared<MenuNumberDial>(
		"Max Defects",
		&cfg.maxDefects,
		false,
		MAX_DEFECTS_MIN,
		MAX_DEFECTS_MAX,
		1,
		"defects",
		[&cfg]() { saveConfiguration(&cfg); }
	);
	auto menuOrdinalType = std::make_shared<MenuOptionSelector>(
		"Ordinal Type", 
		&cfg.ordinalTypeId,
		false,
		ordinalTypes,
		[&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); }
	);

	// Random Integrity
	auto menuRandomIntegrity = std::make_shared<MenuListSelector>("Random Integrity");
	auto menuRandomIntegrityEn = std::make_shared<MenuBoolSelector>(
		"Integrity Enable",
		&cfg.defectIntegrityEnable,
		false,
		"On", "ON",
		"Off", "OFF"
	);
	auto menuRandomIntegrityRate = std::make_shared<MenuDigitThumbwheel>(
		"Train Rate",
		&cfg.defectIntegrityTrainRate,
		false,
		6,
		0,
		true,
		[&cfg, &trackMessages]() {
			if (cfg.defectIntegrityTrainRate == 0) {
				cfg.defectIntegrityTrainRate = 1;
			}
			saveConfiguration(&cfg);
			updateMessages(trackMessages, cfg);
		}
	);

	// Message Bits
	auto menuMilepostEn = std::make_shared<MenuBoolSelector>(
		"Include Milepost",
		&cfg.milepostEnable, 
		false, 
		"On", "ON", 
		"Off", "OFF"
	);
	auto menuTrackNameEn = std::make_shared<MenuBoolSelector>(
		"Include Track Name",
		&cfg.trackNameEnable, 
		false, 
		"On", "ON", 
		"Off", "OFF"
	);
	auto menuAxleEn = std::make_shared<MenuBoolSelector>(
		"Include Axle Count",
		&cfg.axleEnable, 
		false, 
		"On", "ON", 
		"Off", "OFF"
	);
	auto menuSpeedEn = std::make_shared<MenuBoolSelector>(
		"Include Speed",
		&cfg.speedEnable, 
		false, 
		"On", "ON", 
		"Off", "OFF"
	);
	auto menuLengthEn = std::make_shared<MenuBoolSelector>(
		"Include Length",
		&cfg.lengthEnable, 
		false, 
		"On", "ON", 
		"Off", "OFF"
	);
	auto menuDirectionEn = std::make_shared<MenuBoolSelector>(
		"Include Direction",
		&cfg.directionEnable, 
		false, 
		"On", "ON", 
		"Off", "OFF"
	);
	auto menuRailNameEn = std::make_shared<MenuBoolSelector>(
		"Include Rail Name",
		&cfg.railNameEnable, 
		false, 
		"On", "ON", 
		"Off", "OFF"
	);
	auto menuTemperatureEn = std::make_shared<MenuBoolSelector>(
		"Include Temp",
		&cfg.temperatureEnable, 
		false, 
		"On", "ON", 
		"Off", "OFF"
	);

	// Operation Mode
	auto menuOperationMode = std::make_shared<MenuBoolSelector>(
		"Operation Mode",
		&cfg.infrastructureMode,
		false,
		"Infrastructure", "INFR",
		"Defect Detect", "DFCT",
		[&cfg]() { saveConfiguration(&cfg); }
	);

	// Timing
	auto menuTimingConfig = std::make_shared<MenuListSelector>("Timing");
	auto menuDetectorTimeout = std::make_shared<MenuNumberDial>(
		"Detector Timeout",
		&cfg.detectorTimeout,
		false,
		DETECTOR_TIMEOUT_MIN,
		DETECTOR_TIMEOUT_MAX,
		1,
		"sec",
		[&cfg]() { saveConfiguration(&cfg); }
	);
	auto menuSummaryDisplayTime = std::make_shared<MenuNumberDial>(
		"Summary Disp Time",
		&cfg.summaryDisplayTime,
		false,
		SUMMARY_DISP_TIME_MIN,
		SUMMARY_DISP_TIME_MAX,
		1,
		"sec",
		[&cfg]() { saveConfiguration(&cfg); }
	);
	auto menuMsgRepeatTimeout = std::make_shared<MenuNumberDial>(
		"Msg Repeat Timeout",
		&cfg.msgRepeatTimeout,
		false,
		MSG_REPEAT_TIMEOUT_MIN,
		MSG_REPEAT_TIMEOUT_MAX,
		1,
		"sec",
		[&cfg]() { saveConfiguration(&cfg); }
	);

	// Audio
	auto menuAudio = std::make_shared<MenuListSelector>("Audio");
	auto menuVolume = std::make_shared<MenuVolume>(
		"Audio Volume",
		5,
		true,
		150,
		audioGetVolumeStep,
		audioSetVolumeStep,
		[lcd, &cfg]() { cfg.volumeStep = audioGetVolumeStep(); saveConfiguration(&cfg); }
	);
	auto menuNoise = std::make_shared<MenuVolume>(
		"White Noise",
		10,
		false,
		100,
		audioGetNoiseStep,
		audioSetNoiseStep,
		[lcd, &cfg]() { cfg.noiseStep = audioGetNoiseStep(); saveConfiguration(&cfg); }
	);
	auto menuPopcorn = std::make_shared<MenuVolume>(
		"Popcorn Noise",
		10,
		false,
		100,
		audioGetPopcornStep,
		audioSetPopcornStep,
		[lcd, &cfg]() { cfg.popcornStep = audioGetPopcornStep(); saveConfiguration(&cfg); }
	);

	auto menuVocabSelect = std::make_shared<MenuVocabSelect>("Vocab Select", cfg);
	
	// System	
	auto menuSysConfig = std::make_shared<MenuListSelector>("System");
	auto menuMilepostDisplay = std::make_shared<MenuBoolSelector>(
		"Milepost Display",
		&cfg.milepostDisplay,
		false,
		"On", "ON",
		"Off", "OFF",
		[&cfg]() { saveConfiguration(&cfg); }
	);
	auto menuTemperatureDisplay = std::make_shared<MenuBoolSelector>(
		"Temp Display",
		&cfg.temperatureDisplay,
		false,
		"On", "ON",
		"Off", "OFF",
		[&cfg]() { saveConfiguration(&cfg); }
	);
	auto menuBacklightLevel = std::make_shared<MenuPercentageBar>(
		"Backlight Level", 
		[lcd]() { return lcd->getBrightness(); },
		[lcd](uint32_t val) { lcd->setBrightness(val); },
		true,
		255, 
		10,
		[lcd, &cfg]() { cfg.lcdBrightness = lcd->getBrightness(); saveConfiguration(&cfg); }
	);
	auto menuPttDelay = std::make_shared<MenuNumberDial>(
		"PTT Delay",
		[]() -> int32_t { return static_cast<int32_t>(audioGetPttDelay()); },
		[](int32_t val) { audioSetPttDelay(static_cast<uint32_t>(val)); },
		false,
		PTT_DELAY_MIN,
		PTT_DELAY_MAX,
		PTT_DELAY_STEP_MS,
		"ms",
		[&cfg]() { cfg.pttDelay = audioGetPttDelay()/100; saveConfiguration(&cfg); }
	);
	auto menuMinAxleTime = std::make_shared<MenuNumberDial>(
		"Min Axle Time",
		[&cfg]() -> int32_t { return static_cast<int32_t>(cfg.minAxleTime * 100); },
		[&cfg](int32_t val) { cfg.minAxleTime = static_cast<uint8_t>(val / 100); },
		false,
		MIN_AXLE_TIME_MIN,
		MIN_AXLE_TIME_MAX,
		MIN_AXLE_TIME_STEP_US,
		"us",
		[&cfg]() { 
			axleSetMinAxleTime(cfg.minAxleTime * 100); 
			saveConfiguration(&cfg); 
		}
	);
	// Diagnostic	
	auto menuDiagnostics = std::make_shared<MenuListSelector>("Diagnostics");
	auto menuVocabStatus = std::make_shared<MenuVocabStatus>("Vocab Status", cfg, trackMessages);
	auto menuVocabTest = std::make_shared<MenuVocabTest>("Vocab Test");
	auto menuMemoryStatus = std::make_shared<MenuMemoryStatus>("Memory Status");
	auto menuDetectorState = std::make_shared<MenuDetectorState>("Detector State", detectorStateMachines);
	auto menuIoStatus = std::make_shared<MenuIoStatus>("Input/Output");
	auto menuAxleCount = std::make_shared<MenuAxleCount>("Axle Count");
	auto menuVersion = std::make_shared<MenuVersion>("Version");
	auto menuConfigCode = std::make_shared<MenuConfigCode>("Config Code", cfg);
	auto menuReset = std::make_shared<MenuReset>("Factory Reset", cfg);

	// ==========================================
	// Assign Button Callbacks
	// ==========================================
	menuMilepostEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); });
	menuTemperatureEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); });
	menuTrackNameEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); });
	menuAxleEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); });
	menuSpeedEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); });
	menuLengthEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); });
	menuDirectionEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateDirectionNames(&cfg); updateMessages(trackMessages, cfg); });
	menuRailNameEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); });
	menuEntranceMessage->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); });
	menuAlertMessage->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); });
	menuTalkDefectOnly->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateMessages(trackMessages, cfg); });

	// Defect Enable Callbacks
	menuHotJournalEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateAllMenuVisibility(cfg); updateMessages(trackMessages, cfg); });
	menuHotWheelEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateAllMenuVisibility(cfg); updateMessages(trackMessages, cfg); });
	menuHighImpactWheelEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateAllMenuVisibility(cfg); updateMessages(trackMessages, cfg); });
	menuDraggingEquipmentEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateAllMenuVisibility(cfg); updateMessages(trackMessages, cfg); });
	menuHighLoadEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateAllMenuVisibility(cfg); updateMessages(trackMessages, cfg); });
	menuWideLoadEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateAllMenuVisibility(cfg); updateMessages(trackMessages, cfg); });
	menuRandomIntegrityEn->setSaveCallback([&cfg, &trackMessages]() { saveConfiguration(&cfg); updateAllMenuVisibility(cfg); updateMessages(trackMessages, cfg); });

	// Trigger 1 and Trigger 2 mutual-exclusion callbacks
	menuTriggerDir1->setSaveCallback([&cfg]() {
		if (cfg.triggerDirection1Only) {
			cfg.triggerDirection2Only = false;
		}
		saveConfiguration(&cfg);
	});

	menuTriggerDir2->setSaveCallback([&cfg]() {
		if (cfg.triggerDirection2Only) {
			cfg.triggerDirection1Only = false;
		}
		saveConfiguration(&cfg);
	});
		
	// ==========================================
	// Assemble Menus
	// ==========================================
	mainSel->addChild(menuMilepost);

	mainSel->addChild(menuTrackConfig);
	menuTrackConfig->addChild(menuTrackNameA);
	menuTrackConfig->addChild(menuTrackNameB);

	mainSel->addChild(menuAxleConfig);
	menuAxleConfig->addChild(menuMinAxles);
	menuAxleConfig->addChild(menuEntranceAxles);

	mainSel->addChild(menuSpeedConfig);
	menuSpeedConfig->addChild(menuSpeedUnits);
	menuSpeedConfig->addChild(menuSpeedScale);
	menuSpeedConfig->addChild(menuSpeedType);
	menuSpeedConfig->addChild(menuMinSpeed);
	menuSpeedConfig->addChild(menuTooSlowInExitMsg);

	mainSel->addChild(menuDirectionConfig);
	menuDirectionConfig->addChild(menuDirectionName1);
	menuDirectionConfig->addChild(menuDirectionName2);
	menuDirectionConfig->addChild(menuTriggerDir1);
	menuDirectionConfig->addChild(menuTriggerDir2);

	mainSel->addChild(menuRailName);

	mainSel->addChild(menuTemperatureConfig);
	menuTemperatureConfig->addChild(menuTemperatureUnits);
	menuTemperatureConfig->addChild(menuTemperatureType);
	menuTemperatureConfig->addChild(menuMinTemperature);
	menuTemperatureConfig->addChild(menuMaxTemperature);

	mainSel->addChild(menuDefects);
	menuDefects->addChild(menuHotJournal);
	menuHotJournal->addChild(menuHotJournalEn);
	menuHotJournal->addChild(menuHotJournalRate);

	menuDefects->addChild(menuHotWheel);
	menuHotWheel->addChild(menuHotWheelEn);
	menuHotWheel->addChild(menuHotWheelRate);

	menuDefects->addChild(menuHighImpactWheel);
	menuHighImpactWheel->addChild(menuHighImpactWheelEn);
	menuHighImpactWheel->addChild(menuHighImpactWheelRate);

	menuDefects->addChild(menuDraggingEquipment);
	menuDraggingEquipment->addChild(menuDraggingEquipmentEn);
	menuDraggingEquipment->addChild(menuDraggingEquipmentRate);

	menuDefects->addChild(menuHighLoad);
	menuHighLoad->addChild(menuHighLoadEn);
	menuHighLoad->addChild(menuHighLoadRate);

	menuDefects->addChild(menuWideLoad);
	menuWideLoad->addChild(menuWideLoadEn);
	menuWideLoad->addChild(menuWideLoadRate);

	mainSel->addChild(menuMessages);
	menuMessages->addChild(menuEntranceMessage);
	menuMessages->addChild(menuAlertMessage);
	menuMessages->addChild(menuExitMessage);
	menuExitMessage->addChild(menuTalkDefectOnly);
	menuExitMessage->addChild(menuMaxDefects);
	menuExitMessage->addChild(menuOrdinalType);
	menuMessages->addChild(menuRandomIntegrity);
	menuRandomIntegrity->addChild(menuRandomIntegrityEn);
	menuRandomIntegrity->addChild(menuRandomIntegrityRate);
	menuMessages->addChild(menuMilepostEn);
	menuMessages->addChild(menuTrackNameEn);
	menuMessages->addChild(menuAxleEn);
	menuMessages->addChild(menuSpeedEn);
	menuMessages->addChild(menuLengthEn);
	menuMessages->addChild(menuDirectionEn);
	menuMessages->addChild(menuRailNameEn);
	menuMessages->addChild(menuTemperatureEn);

//	mainSel->addChild(menuOperationMode);

	mainSel->addChild(menuTimingConfig);
	menuTimingConfig->addChild(menuDetectorTimeout);
	menuTimingConfig->addChild(menuSummaryDisplayTime);
	menuTimingConfig->addChild(menuMsgRepeatTimeout);

	mainSel->addChild(menuAudio);
	menuAudio->addChild(menuVolume);
	menuAudio->addChild(menuNoise);
	menuAudio->addChild(menuPopcorn);
	menuAudio->addChild(menuVocabSelect);

	mainSel->addChild(menuSysConfig);
	menuSysConfig->addChild(menuMilepostDisplay);
	menuSysConfig->addChild(menuTemperatureDisplay);
	menuSysConfig->addChild(menuBacklightLevel);
	menuSysConfig->addChild(menuPttDelay);
	menuSysConfig->addChild(menuMinAxleTime);

	mainSel->addChild(menuDiagnostics);
	menuDiagnostics->addChild(menuVocabStatus);
	menuDiagnostics->addChild(menuVocabTest);
	menuDiagnostics->addChild(menuDetectorState);
	menuDiagnostics->addChild(menuIoStatus);
	menuDiagnostics->addChild(menuAxleCount);
	menuDiagnostics->addChild(menuMemoryStatus);
	menuDiagnostics->addChild(menuVersion);
	menuDiagnostics->addChild(menuConfigCode);
	menuDiagnostics->addChild(menuReset);

	// Bind non-owning weak references for dynamic visibility updates
	refHotJournalRate = menuHotJournalRate;
	refHotWheelRate = menuHotWheelRate;
	refHighImpactWheelRate = menuHighImpactWheelRate;
	refDraggingEquipmentRate = menuDraggingEquipmentRate;
	refHighLoadRate = menuHighLoadRate;
	refWideLoadRate = menuWideLoadRate;
	refRandomIntegrityRate = menuRandomIntegrityRate;
	refRandomIntegrity = menuRandomIntegrity;
	refRandomIntegrityEn = menuRandomIntegrityEn;
	refMinTemperature = menuMinTemperature;
	refMaxTemperature = menuMaxTemperature;

	refDefects = menuDefects;
	refMessages = menuMessages;
	refEntranceMessage = menuEntranceMessage;
	refAlertMessage = menuAlertMessage;
	refExitMessage = menuExitMessage;
	refTalkDefectOnly = menuTalkDefectOnly;
	refOrdinalType = menuOrdinalType;
	refMaxDefects = menuMaxDefects;
	refMilepostEn = menuMilepostEn;
	refTrackNameEn = menuTrackNameEn;
	refAxleEn = menuAxleEn;
	refSpeedEn = menuSpeedEn;
	refLengthEn = menuLengthEn;
	refDirectionEn = menuDirectionEn;
	refRailNameEn = menuRailNameEn;
	refTemperatureEn = menuTemperatureEn;

	refTrackConfig = menuTrackConfig;
	refTrackNameA = menuTrackNameA;
	refTrackNameB = menuTrackNameB;
	refDirectionName1 = menuDirectionName1;
	refDirectionName2 = menuDirectionName2;
	refRailName = menuRailName;
	refVocabSelect = menuVocabSelect;

	updateAllMenuVisibility(cfg);
	
	return home;
}