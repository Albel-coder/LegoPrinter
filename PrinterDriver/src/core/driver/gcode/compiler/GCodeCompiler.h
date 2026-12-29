#pragma once

#include "../motion/MotionPlanner.h"
#include "BacklashCompensator.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// ---------------- Протокол "поток траектории" v2 ----------------
// Формат байтов тот же, что в v1. Отличие: события пера больше НЕ блокируют хаб,
// паузы под ход Z хост закладывает в поток сам. Нужен новый main.py.
// Первый байт каждой записи в BLE: 0x06 = команда Pybricks WRITE_STDIN.
constexpr uint8_t PYBRICKS_WRITE_STDIN = 0x06;
constexpr uint8_t STREAM_VERSION = 2;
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
	uint16_t syncTolerance = 12;
	double   estimatedDurationSec = 0.0;
	size_t   takeupsMoving = 0;                 // люфт выбран на ходу
	size_t   takeupsWaiting = 0;                // пришлось подождать на развороте
};

struct PrinterConfig {
	double stepsPerMmX = 5.0;
	double stepsPerMmY = 5.0;

	double maxFeedrate = 12000.0;       // мм/мин
	double feedScale = 1.6;             // ускорение рисования: во сколько раз быстрее подачи из G-code
	double defaultFeedrate = 1000.0;

	int zUpAngle = 90;
	int zDownAngle = 0;

	// Движение с опущенным пером (шаг = градус мотора)
	double maxAccel = 1800.0;
	double maxVelocitySteps = 1200.0;
	double lateralAccel = 3500.0;       // меньше = медленнее и точнее на поворотах
	double curveWindow = 8.0;           // шагов
	double simplifyTolMm = 0.1;         // убирает "ступеньки" контура
	double smoothSec = 0.06;            // сглаживание скорости во времени (рывок)

	// Люфт: полный мёртвый ход в мм G-code
	double backlashXMm = 9.0;
	double backlashYMm = 26.0;
	double reversalMinMm = 0.6;         // ход назад меньше этого = дрожание контура
	double cornerClipMm = 0.6;          // сколько можно подрезать вершину, чтобы выбрать люфт на ходу
	double cornerClipMaxMm = 1.2;       // столько - только там, где иначе пришлось бы остановиться
	double cornerRoundMm = 0.3;         // скругление острых углов, 0 = выключено
	double glideSpeed = 60.0;           // шаги/с: с такой скоростью хотим проходить разворот
	double takeupVelocity = 1200.0;     // шаги/с
	double takeupAccel = 7000.0;        // в зазоре мотор не нагружен
	double minWindowSpeed = 30.0;       // медленнее этого не ползём, а ждём на месте

	// Холостые ходы и перо
	double travelVelocity = 1400.0;
	double travelAccel = 3000.0;
	double approachMm = 1.6;            // заход на начало штриха с нужной стороны
	double settleSec = 0.10;            // моторы доходят перед опусканием пера
	double penDownSec = 0.45;           // время на опускание Z
	double penUpSec = 0.22;             // перо успевает оторваться от бумаги

	double leadTauSec = 0.09;           // упреждение отставания мотора, 0 = выключено
	double takeupLeadSec = 0.06;        // то же для выбора люфта: перелёт здесь сдвигает перо, поэтому меньше

	uint16_t startThreshold = 800;      // записей (8 с движения)
	uint16_t syncTolerance = 12;        // градусы мотора, страховка перед опусканием пера
};

class GCodeCompiler {
public:
	explicit GCodeCompiler(const PrinterConfig& printerConfig);

	bool compile(const std::string& filename, MotionProgram& output);

private:
	struct Stroke {                          // всё, что рисуется без отрыва пера
		std::vector<motion::Vec2> pts;       // шаги, дробные
		std::vector<double> feed;            // шаги/с для каждого отрезка
		std::vector<motion::Vec2> approach;  // холостой путь G-code перед штрихом
	};
	struct Job {
		std::vector<Stroke> strokes;
		std::vector<motion::Vec2> tail;      // холостой путь после последнего штриха
		motion::Vec2 end;
	};
	struct State {
		motion::Vec2 pen;                    // где перо на бумаге
		motion::Vec2 motor;                  // где мотор (перо +- люфт/2)
		int32_t sentX = 0, sentY = 0;        // что уже записано в поток
	};

	PrinterConfig config;

	bool parse(const std::string& filename, Job& job) const;
	motion::PlannerConfig plannerConfig() const;
	Stroke chooseStart(const Stroke& stroke) const;
	// Развороты одной оси с подрезкой вершин; gap - люфт в шагах
	backlash::AxisPlan planAxis(std::vector<double>& p, const std::vector<double>& s, double spm, double gap) const;
	void drawStroke(const Stroke& stroke, State& st, MotionProgram& program) const;
	// Ось с нулевой компенсацией люфта повторяет холостой путь G-code буквально
	// (иначе калибровочные тесты теряют заход с нужной стороны).
	void travel(const std::vector<motion::Vec2>& path, const motion::Vec2& target, int dirX, int dirY,
		State& st, MotionProgram& program) const;
	void moveMotors(const std::vector<double>& wayX, const std::vector<double>& wayY,
		State& st, MotionProgram& program) const;
	// ox/oy - часть траектории, отвечающая за выбор люфта (пусто = нет)
	void emit(const std::vector<double>& mx, const std::vector<double>& my,
		const std::vector<double>& ox, const std::vector<double>& oy,
		double leadSec, State& st, MotionProgram& program) const;
	size_t smoothWindow() const;
};
