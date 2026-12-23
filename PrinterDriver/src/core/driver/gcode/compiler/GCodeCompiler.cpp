#include "GCodeCompiler.h"
#include "../logging/LogManager.h"
#include "BacklashCompensator.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>

GCodeCompiler::GCodeCompiler(const PrinterConfig& printerConfig)
	: config(printerConfig)
{
}

bool GCodeCompiler::compile(const std::string& filename, MotionProgram& output) {
	std::vector<Move> moves;
	if (!parse(filename, moves)) return false;

	output = MotionProgram{};
	output.zUpAngle = static_cast<int16_t>(config.zUpAngle);
	output.zDownAngle = static_cast<int16_t>(config.zDownAngle);
	output.startThreshold = config.startThreshold;
	output.syncTolerance = config.syncTolerance;

	buildStream(compensate(moves, output), output);

	LOG_INFO("Stream: records=%zu motion=%.1f s takeups hidden=%zu inserted=%zu",
		output.stream.size() / 2, output.estimatedDurationSec,
		output.takeupsHidden, output.takeupsInserted);
	return true;
}

// ============================================================
// 1. G-code -> движения пера в шагах
// ============================================================
bool GCodeCompiler::parse(const std::string& filename, std::vector<Move>& moves) const {
	std::ifstream file(filename);
	if (!file.is_open()) {
		LOG_ERROR("Cannot open g-code: %s", filename.c_str());
		return false;
	}

	constexpr double PI = 3.14159265358979323846;
	const double stepsPerMm = std::max(config.stepsPerMmX, config.stepsPerMmY);

	bool absolute = true;
	double curX = 0.0, curY = 0.0, curZ = 0.0;
	double feedG0 = config.maxFeedrate, feedG1 = config.defaultFeedrate;
	int32_t stepX = 0, stepY = 0;
	bool hasXY = false;

	auto lineTo = [&](double x, double y, double feed) {
		const auto tx = static_cast<int32_t>(std::lround(x * config.stepsPerMmX));
		const auto ty = static_cast<int32_t>(std::lround(y * config.stepsPerMmY));
		if (tx == stepX && ty == stepY) return;
		Move m;
		m.x0 = stepX; m.y0 = stepY; m.x1 = tx; m.y1 = ty;
		m.velocity = std::min(feed, config.maxFeedrate) / 60.0 * stepsPerMm;
		moves.push_back(m);
		stepX = tx; stepY = ty;
		hasXY = true;
		};

	std::string line;
	while (std::getline(file, line)) {
		const size_t comment = line.find(';');
		if (comment != std::string::npos) line.erase(comment);

		std::istringstream stream(line);
		std::string command;
		if (!(stream >> command)) continue;
		for (char& c : command) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

		if (command == "G90") { absolute = true; continue; }
		if (command == "G91") { absolute = false; continue; }
		if (command == "M2" || command == "M30") break;

		const bool isLine = command == "G0" || command == "G1";
		const bool isArc = command == "G2" || command == "G3";
		if (!isLine && !isArc) continue;

		double x = curX, y = curY, z = curZ;
		double i = 0.0, j = 0.0, r = 0.0, f = -1.0;
		bool hasX = false, hasY = false, hasIJ = false, hasR = false;

		std::string token;
		while (stream >> token) {
			const char axis = static_cast<char>(std::toupper(static_cast<unsigned char>(token[0])));
			const double value = std::stod(token.substr(1));
			switch (axis) {
			case 'X': x = absolute ? value : curX + value; hasX = true; break;
			case 'Y': y = absolute ? value : curY + value; hasY = true; break;
			case 'Z': z = absolute ? value : curZ + value; break;
			case 'I': i = value; hasIJ = true; break;
			case 'J': j = value; hasIJ = true; break;
			case 'R': r = value; hasR = true; break;
			case 'F': f = value; break;
			}
		}
		if (f > 0.0) (command == "G0" ? feedG0 : feedG1) = f;

		if (std::abs(z - curZ) > 1e-9) {
			Move m;
			m.isZ = true;
			m.penUp = z > curZ;
			moves.push_back(m);
			curZ = z;
		}

		if (isLine) {
			lineTo(x, y, command == "G0" ? feedG0 : feedG1);
			curX = x; curY = y;
			continue;
		}

		// --- дуги ---
		const bool cw = command == "G2";
		const bool fullCircle = !hasX && !hasY;
		double cx, cy;
		if (hasIJ) {
			cx = curX + i;
			cy = curY + j;
		}
		else if (hasR) {
			const double chord = std::hypot(x - curX, y - curY);
			if (chord < 1e-9 || chord > 2.0 * std::abs(r) + 1e-6) {
				LOG_ERROR("G2/G3: bad R arc (chord=%.3f R=%.3f)", chord, r);
				return false;
			}
			const double h = std::sqrt(std::max(0.0, r * r - chord * chord / 4.0));
			const double sign = (cw == (r > 0)) ? -1.0 : 1.0;
			cx = (curX + x) / 2.0 + sign * h * (y - curY) / chord;
			cy = (curY + y) / 2.0 - sign * h * (x - curX) / chord;
		}
		else {
			LOG_ERROR("G2/G3: neither I/J nor R given");
			return false;
		}

		const double radius = (std::hypot(curX - cx, curY - cy) + std::hypot(x - cx, y - cy)) / 2.0;
		if (radius < 1e-6) {
			LOG_ERROR("G2/G3: zero radius");
			return false;
		}
		const double a0 = std::atan2(curY - cy, curX - cx);
		double sweep = std::atan2(y - cy, x - cx) - a0;
		if (cw) { while (sweep >= 0.0) sweep -= 2.0 * PI; }
		else { while (sweep <= 0.0) sweep += 2.0 * PI; }
		if (fullCircle) sweep = cw ? -2.0 * PI : 2.0 * PI;

		int n = static_cast<int>(std::ceil(std::abs(sweep) * radius / 0.4));
		n = std::min(std::max(n, 4), 512);
		for (int k = 1; k <= n; ++k) {
			const double a = a0 + sweep * k / n;
			lineTo(cx + radius * std::cos(a), cy + radius * std::sin(a), feedG1);
		}
		curX = x; curY = y;
	}

	if (!hasXY) {
		LOG_ERROR("No XY motion in g-code");
		return false;
	}
	return true;
}

// ============================================================
// 2. Люфт. КОГДА и СКОЛЬКО компенсировать решает тот же BacklashAxis,
// меняется только то, куда кладётся ход мотора.
// ============================================================
std::vector<GCodeCompiler::Move> GCodeCompiler::compensate(
	const std::vector<Move>& in, MotionProgram& program) const
{
	BacklashAxis axisX(config.backlashXMm, config.stepsPerMmX, config.backlashMinFlipMm);
	BacklashAxis axisY(config.backlashYMm, config.stepsPerMmY, config.backlashMinFlipMm);
	std::vector<Move> out;
	int32_t penX = 0, penY = 0;

	// Пытаемся спрятать выбор люфта в предыдущие отрезки, где эта ось пера стоит.
	// Пока мотор идёт по зазору, перо по этой оси не двигается, а другая ось рисует.
	auto hide = [&](bool isX, int32_t take) {
		if (take == 0) return true;
		std::vector<size_t> found;
		double idle = 0.0, room = 0.0;
		for (size_t k = out.size(); k-- > 0; ) {
			const Move& m = out[k];
			if (m.isZ) continue;
			if (m.isTakeup) break;
			idle += std::abs(isX ? m.x1 - m.x0 : m.y1 - m.y0);
			const int32_t already = isX ? m.ox : m.oy;
			if (idle > config.hideToleranceSteps || already != 0) break;
			found.push_back(k);
			room += std::hypot(double(m.x1 - m.x0), double(m.y1 - m.y0));
		}
		if (found.empty() || room < std::abs(take) * config.hideMinRoomRatio) return false;

		std::reverse(found.begin(), found.end());
		double passed = 0.0;
		int32_t given = 0;
		for (size_t k : found) {
			Move& m = out[k];
			passed += std::hypot(double(m.x1 - m.x0), double(m.y1 - m.y0));
			const auto upto = static_cast<int32_t>(std::llround(take * passed / room));
			(isX ? m.ox : m.oy) = upto - given;
			given = upto;
		}
		out[found.back()].endsTakeup = true;
		++program.takeupsHidden;
		return true;
		};

	auto insert = [&](int32_t tx, int32_t ty) {
		if (tx == 0 && ty == 0) return;
		Move m;
		m.x0 = m.x1 = penX;
		m.y0 = m.y1 = penY;
		m.ox = tx; m.oy = ty;
		m.velocity = config.takeupVelocity;
		m.isTakeup = m.endsTakeup = true;
		out.push_back(m);
		++program.takeupsInserted;
		};

	for (const Move& m : in) {
		if (m.isZ) { out.push_back(m); continue; }
		int32_t tx = axisX.takeup(m.x0, m.x1);
		int32_t ty = axisY.takeup(m.y0, m.y1);
		if (hide(true, tx)) tx = 0;
		if (hide(false, ty)) ty = 0;
		insert(tx, ty);
		out.push_back(m);
		penX = m.x1; penY = m.y1;
	}
	insert(-axisX.offset(), -axisY.offset());   // вернуть моторы в положение без компенсации
	return out;
}

// ============================================================
// 3. Движения -> поток. Цепочка рвётся только там, где остановка неизбежна:
// перо вверх/вниз и отдельный выбор люфта (если syncAtTakeup).
// ============================================================
void GCodeCompiler::buildStream(const std::vector<Move>& moves, MotionProgram& program) const {
	std::vector<motion::MoveSegment> chunk;
	int32_t motorX = 0, motorY = 0;

	auto flush = [&]() { sampleChunk(chunk, motorX, motorY, program); };
	auto event = [&](uint8_t code) {
		program.stream.push_back(EVENT_MARK);
		program.stream.push_back(code);
		};

	for (const Move& m : moves) {
		if (m.isZ) {
			flush();
			event(m.penUp ? EV_PEN_UP : EV_PEN_DOWN);
			continue;
		}

		motion::MoveSegment s;
		s.dx = m.x1 - m.x0 + m.ox;
		s.dy = m.y1 - m.y0 + m.oy;
		s.length = std::hypot(double(s.dx), double(s.dy));
		if (s.length < 0.5) continue;
		s.requestedVelocity = m.velocity;
		if (m.isTakeup) s.accel = config.takeupAccel;
		if (m.endsTakeup) s.maxExitVelocity = config.takeupExitSpeed;

		const bool sync = m.isTakeup && config.syncAtTakeup;
		if (sync) { flush(); event(EV_SYNC); }
		chunk.push_back(s);
		if (sync) { flush(); event(EV_SYNC); }
	}
	flush();
	event(EV_END);
}

// ============================================================
// 4. Планирование цепочки и нарезка профиля по 10 мс (по непрерывному времени,
// поэтому длительности отрезков не округляются и на стыках нет ступенек).
// ============================================================
void GCodeCompiler::sampleChunk(std::vector<motion::MoveSegment>& chunk,
	int32_t& motorX, int32_t& motorY, MotionProgram& program) const
{
	if (chunk.empty()) return;

	motion::PlannerConfig pc;
	pc.maxAccel = config.maxAccel;
	pc.junctionDeviation = config.junctionDeviation;
	pc.maxVelocity = config.maxVelocitySteps;
	pc.junctionMinFactor = config.junctionMinFactor;
	const auto plan = motion::MotionPlanner(pc).plan(chunk);

	double total = 0.0;
	for (const auto& p : plan) total += p.durationSec;
	const auto n = std::max<size_t>(1, static_cast<size_t>(std::ceil(total / SAMPLE_SEC)));

	std::vector<double> px(n + 1), py(n + 1);
	size_t seg = 0;
	double segStart = 0.0, baseX = motorX, baseY = motorY;
	for (size_t k = 0; k <= n; ++k) {
		const double t = total * k / n;
		while (seg + 1 < plan.size() && t > segStart + plan[seg].durationSec) {
			segStart += plan[seg].durationSec;
			baseX += chunk[seg].dx;
			baseY += chunk[seg].dy;
			++seg;
		}
		const auto& p = plan[seg];
		const double len = chunk[seg].length;
		const double local = std::min(std::max(t - segStart, 0.0), p.durationSec);
		double s;
		if (local <= p.tAcc) {
			s = p.vEntry * local + 0.5 * p.accel * local * local;
		}
		else if (local <= p.tAcc + p.tCruise) {
			s = p.vEntry * p.tAcc + 0.5 * p.accel * p.tAcc * p.tAcc
				+ p.vPeak * (local - p.tAcc);
		}
		else {                              // торможение считаем от конца отрезка
			const double rest = p.durationSec - local;
			s = len - (p.vExit * rest + 0.5 * p.accel * rest * rest);
		}
		const double frac = std::min(std::max(s / len, 0.0), 1.0);
		px[k] = baseX + chunk[seg].dx * frac;
		py[k] = baseY + chunk[seg].dy * frac;
	}

	int32_t endX = motorX, endY = motorY;
	for (const auto& s : chunk) { endX += s.dx; endY += s.dy; }
	px[n] = endX;
	py[n] = endY;

	int32_t sentX = motorX, sentY = motorY;
	auto emit = [&](double x, double y) {
		const int32_t dx = std::min(127, std::max(-127, static_cast<int32_t>(std::lround(x)) - sentX));
		const int32_t dy = std::min(127, std::max(-127, static_cast<int32_t>(std::lround(y)) - sentY));
		program.stream.push_back(static_cast<uint8_t>(static_cast<int8_t>(dx)));
		program.stream.push_back(static_cast<uint8_t>(static_cast<int8_t>(dy)));
		sentX += dx;
		sentY += dy;
		program.estimatedDurationSec += SAMPLE_SEC;
		};

	// Упреждение: команда = позиция + tau * скорость. На концах скорость 0.
	const double k2 = config.leadTauSec / (2.0 * SAMPLE_SEC);
	for (size_t k = 1; k < n; ++k) {
		emit(px[k] + k2 * (px[k + 1] - px[k - 1]),
			py[k] + k2 * (py[k + 1] - py[k - 1]));
	}
	do { emit(endX, endY); } while (sentX != endX || sentY != endY);

	motorX = endX;
	motorY = endY;
	chunk.clear();
}
