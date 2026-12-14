#pragma once

#include <Arduino.h>
#include <vector>
#include <array>
#include "src/menu/menu.h"
#include "configuration.h"
#include "data.h"
#include "sound.h"
#include "audio.h"
#include "messages.h"
#include "state-machine.h"


enum class MenuHomeState {
        STANDBY,
        ACTIVE,
        MESSAGE,
        WAIT,
};

class MenuHome : public Menu
{
	private:
		bool backlightState = false;
		bool delayBacklightOff = false;
		bool muteState = false;
		unsigned long backlightDelayStartTime = 0;
		unsigned long waitStartTime = 0;
		const DetectorConfiguration &cfg;
		DataBundle* data;
		MenuHomeState state = MenuHomeState::STANDBY;
		void renderHomeUI(const char* statusText);
		void renderMessage(const std::string& message);
		int getLastSpokenTrack() const;
		std::string dispString;
		std::string lastDisplayedMessage;
	public:
		MenuHome(const std::string &n, const DetectorConfiguration &c, DataBundle* d) 
			: Menu(n), cfg(c), data(d) { state = MenuHomeState::STANDBY; }
		void onEnter() override;
		MenuEvent update() override;
};

class MenuVolume : public Menu
{
	private:
		int32_t currentVal = 0;   // Internal percentage (0 to maxPercent)
		uint32_t stepSize;    // Percentage increment per step
		bool allowOver;       // Whether values > 100% are allowed
		uint32_t maxPercent;  // Maximum allowed percentage

	public:
		// Constructor using std::function callbacks with configurable range options
		MenuVolume(const std::string &name, 
		           uint32_t step,
		           bool allowBoost,
		           uint32_t maxBoostPercent,
		           std::function<uint32_t()> getter,
		           std::function<void(uint32_t)> setter, 
				   std::function<void()> onSave = nullptr)
			: Menu(name), 
			  stepSize(step > 0 ? step : 5), 
			  allowOver(allowBoost), 
			  maxPercent(allowBoost ? maxBoostPercent : 100)
		{
			getFunc32 = std::move(getter);
			setFunc32 = std::move(setter);
			saveCallback = std::move(onSave);
		}
		
		void onEnter() override;
		MenuEvent update() override;
};

class MenuVocabStatus : public Menu
{
private:
	const DetectorConfiguration &cfg;
	const MessageBundle &trackMessages;
	size_t requiredWordCount = 0;

public:
	MenuVocabStatus(const std::string &name, const DetectorConfiguration &c, const MessageBundle &msgs)
		: Menu(name), cfg(c), trackMessages(msgs) {}

	void onEnter() override;
	MenuEvent update() override;
};

class MenuVocabTest : public Menu
{
private:
	size_t currentIndex;

public:
	MenuVocabTest(const std::string &name)
		: Menu(name), currentIndex(0) {}

	void onEnter() override;
	MenuEvent update() override;
};

class MenuReset : public Menu
{
private:
	uint8_t pressCount = 0;
	DetectorConfiguration &cfg;

public:
	MenuReset(const std::string &name, DetectorConfiguration &c)
		: Menu(name), cfg(c) {}

	void onEnter() override;
	MenuEvent update() override;
};

class MenuVocabSelect : public Menu
{
private:
	DetectorConfiguration &cfg;
	std::vector<std::string> options;
	uint32_t currentVal = 0;
	uint32_t topIndex = 0;

public:
	MenuVocabSelect(const std::string &name, DetectorConfiguration &c)
		: Menu(name), cfg(c) {}

	void onEnter() override;
	MenuEvent update() override;
};

class MenuMemoryStatus : public Menu
{
public:
	MenuMemoryStatus(const std::string &name)
		: Menu(name) {}

	void onEnter() override { Menu::onEnter(); }
	MenuEvent update() override;
};

class MenuVersion : public Menu
{
public:
	MenuVersion(const std::string &name)
		: Menu(name) {}

	void onEnter() override { Menu::onEnter(); }
	MenuEvent update() override;
};

class MenuConfigCode : public Menu
{
private:
	const DetectorConfiguration &cfg;
	std::string configCode;
	size_t currentPage = 0;

public:
	MenuConfigCode(const std::string &name, const DetectorConfiguration &c)
		: Menu(name), cfg(c) {}

	void onEnter() override;
	MenuEvent update() override;
};

class MenuDetectorState : public Menu
{
private:
	const std::array<DetectorStateMachine, 2> &sm;

public:
	MenuDetectorState(const std::string &name, const std::array<DetectorStateMachine, 2> &stateMachines)
		: Menu(name), sm(stateMachines) {}

	void onEnter() override { Menu::onEnter(); }
	MenuEvent update() override;
};

class MenuIoStatus : public Menu
{
public:
	MenuIoStatus(const std::string &name)
		: Menu(name) {}

	void onEnter() override;
	MenuEvent update() override;
};

class MenuAxleCount : public Menu
{
public:
	MenuAxleCount(const std::string &name)
		: Menu(name) {}

	void onEnter() override;
	MenuEvent update() override;
};
