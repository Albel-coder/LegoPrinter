#pragma once

#include "../motion/MotionPlanner.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// ---------------- Протокол "поток траектории" v1 ----------------
// Первый байт каждой записи в BLE: 0x06 = команда Pybricks WRITE_STDIN.
// Прошивка хаба его снимает, в stdin он не попадает.
constexpr uint8_t PYBRICKS_WRITE_STDIN = 0x06;
constexpr uint8_t STREAM_VERSION = 1;
constexpr uint8_t CMD_START = 0x10;
constexpr uint8_t CMD_DATA = 0x11;
constexpr size_t  MAX_BLE_PACKET_SIZE = 147;   // проверенный на твоём хабе размер

// Запись потока = 2 байта: int8 dx, int8 dy (смещение моторов за SAMPLE_SEC),
// либо событие: EVENT_MARK, код.
constexpr double  SAMPLE_SEC = 0.010;
constexpr uint8_t EVENT_MARK = 0x80;
constexpr uint8_t EV_PEN_UP = 1;
constexpr uint8_t EV_PEN_DOWN = 2;
constexpr uint8_t EV_SYNC = 3;                  // дождаться моторов
constexpr uint8_t EV_END = 4;

struct MotionProgram {
	std::vector<uint8_t> stream;
	int16_t  zUpAngle = 90;
	int16_t  zDownAngle = 0;
	uint16_t startThreshold = 800;
	uint16_t syncTolerance = 6;
	double   estimatedDurationSec = 0.0;        // без времени Z и синхронизаций
	size_t   takeupsHidden = 0;
	size_t   takeupsInserted = 0;
};

struct PrinterConfig {
	double stepsPerMmX = 5.0;
	double stepsPerMmY = 5.0;

	double maxFeedrate = 12000.0;       // мм/мин
	double defaultFeedrate = 1000.0;

	int zUpAngle = 90;
	int zDownAngle = 0;

	// Планировщик (шаг = градус мотора)
	double maxAccel = 1000.0;
	double junctionDeviation = 3.0;
	double maxVelocitySteps = 1200.0;
	double junctionMinFactor = 0.0;

	// Люфт: полный мёртвый ход в мм G-code
	double backlashXMm = 30.0;
	double backlashYMm = 45.0;
	double backlashMinFlipMm = 1.5;

	double takeupVelocity = 1000.0;     // шаги/с, выбор люфта
	double takeupAccel = 5000.0;        // в зазоре мотор не нагружен
	double takeupExitSpeed = 200.0;     // скорость в момент касания зуба
	double hideToleranceSteps = 2.0;    // насколько ось может "стоять неточно", пока в ней прячется люфт
	double hideMinRoomRatio = 0.05;     // мин. длина пути пера (в долях люфта), в которой можно спрятать выбор
	bool   syncAtTakeup = false; // was true         // ждать моторы вокруг отдельного выбора люфта

	double leadTauSec = 0.09;           // упреждение отставания мотора, 0 = выключено

	uint16_t startThreshold = 800;      // записей (8 с движения)
	uint16_t syncTolerance = 6;         // градусы мотора
};

class GCodeCompiler {
public:
	explicit GCodeCompiler(const PrinterConfig& printerConfig);

	bool compile(const std::string& filename, MotionProgram& output);

private:
	struct Move {
		bool    isZ = false;
		bool    penUp = false;           // только для isZ
		int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // позиция пера, шаги
		int32_t ox = 0, oy = 0;          // добавка мотора на выбор люфта
		double  velocity = 0.0;
		bool    isTakeup = false;        // отдельный выбор люфта, перо стоит
		bool    endsTakeup = false;      // в конце отрезка зуб касается рейки
	};

	PrinterConfig config;

	bool parse(const std::string& filename, std::vector<Move>& moves) const;
	std::vector<Move> compensate(const std::vector<Move>& in, MotionProgram& program) const;
	void buildStream(const std::vector<Move>& moves, MotionProgram& program) const;
	void sampleChunk(std::vector<motion::MoveSegment>& chunk,
		int32_t& motorX, int32_t& motorY, MotionProgram& program) const;
};
