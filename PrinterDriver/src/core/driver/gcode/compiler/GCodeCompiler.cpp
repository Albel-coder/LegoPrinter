#include "GCodeCompiler.h"
#include "../logging/LogManager.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>

namespace {
	constexpr double DT = 0.002;            // внутренний шаг расчёта траектории
	constexpr size_t DECIM = 5;             // 5 * DT = одна запись потока

	void event(uint8_t code, MotionProgram& program) {
		program.stream.push_back(EVENT_MARK);
		program.stream.push_back(code);
	}

	void hold(double seconds, MotionProgram& program) {   // стоять на месте
		const auto n = static_cast<size_t>(std::llround(seconds / SAMPLE_SEC));
		program.stream.insert(program.stream.end(), n * 2, 0);
	}
}

GCodeCompiler::GCodeCompiler(const PrinterConfig& printerConfig)
	: config(printerConfig)
{
}

size_t GCodeCompiler::smoothWindow() const {
	return std::max<size_t>(1, static_cast<size_t>(config.smoothSec / 2.0 / DT));
}

bool GCodeCompiler::compile(const std::string& filename, MotionProgram& output) {
	Job job;
	if (!parse(filename, job)) return false;

	output = MotionProgram{};
	output.zUpAngle = static_cast<int16_t>(config.zUpAngle);
	output.zDownAngle = static_cast<int16_t>(config.zDownAngle);
	output.startThreshold = config.startThreshold;
	output.syncTolerance = config.syncTolerance;

	State st;
	event(EV_PEN_UP, output);
	hold(config.penUpSec, output);

	for (size_t i = 0; i < job.strokes.size(); ++i) {
		drawStroke(job.strokes[i], st, output);
		hold(0.05, output);
		event(EV_PEN_UP, output);
		hold(config.penUpSec, output);
	}

	// Конечная точка G-code, моторы без компенсации (перо уже поднято)
	std::vector<double> lastX{ st.motor.x }, lastY{ st.motor.y };
	for (const auto& p : job.tail) {
		if (config.backlashXMm <= 0.0) lastX.push_back(p.x);
		if (config.backlashYMm <= 0.0) lastY.push_back(p.y);
	}
	lastX.push_back(job.end.x);
	lastY.push_back(job.end.y);
	moveMotors(lastX, lastY, st, output);
	event(EV_END, output);

	output.estimatedDurationSec = output.stream.size() / 2 * SAMPLE_SEC;
	LOG_INFO("Stream: records=%zu time=%.1f s strokes=%zu takeups moving=%zu waiting=%zu",
		output.stream.size() / 2, output.estimatedDurationSec, job.strokes.size(),
		output.takeupsMoving, output.takeupsWaiting);
	return true;
}

// ============================================================
// 1. G-code -> штрихи (дробные шаги, без округления!)
// ============================================================
bool GCodeCompiler::parse(const std::string& filename, Job& job) const {
	std::ifstream file(filename);
	if (!file.is_open()) {
		LOG_ERROR("Cannot open g-code: %s", filename.c_str());
		return false;
	}

	constexpr double PI = 3.14159265358979323846;
	const double stepsPerMm = std::max(config.stepsPerMmX, config.stepsPerMmY);

	bool absolute = true;
	bool penDown = true;                    // Z мотора при старте в нуле = опущен
	bool open = false;
	double curX = 0.0, curY = 0.0, curZ = 0.0;
	double feedG0 = config.maxFeedrate, feedG1 = config.defaultFeedrate;
	motion::Vec2 pos;
	Stroke stroke;
	std::vector<motion::Vec2> air;          // холостые перемещения до следующего штриха

	auto begin = [&]() {
		stroke = Stroke{};
		stroke.pts.push_back(pos);
		stroke.approach = std::move(air);
		air.clear();
		open = true;
		};
	auto close = [&]() {
		if (open) job.strokes.push_back(std::move(stroke));
		open = false;
		};
	auto lineTo = [&](double x, double y, double feed) {
		const motion::Vec2 to{ x * config.stepsPerMmX, y * config.stepsPerMmY };
		if (std::abs(to.x - pos.x) < 1e-9 && std::abs(to.y - pos.y) < 1e-9) return;
		if (penDown) {
			if (!open) begin();
			stroke.pts.push_back(to);
			stroke.feed.push_back(std::max(1.0,
				std::min(feed * config.feedScale, config.maxFeedrate) / 60.0 * stepsPerMm));
		}
		else air.push_back(to);
		pos = to;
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
			const bool down = z < curZ;
			if (down != penDown) {
				penDown = down;
				if (down) begin();
				else close();
			}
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

	close();
	job.tail = std::move(air);
	job.end = pos;

	if (job.strokes.empty()) {
		LOG_ERROR("Nothing to draw in g-code");
		return false;
	}
	return true;
}

motion::PlannerConfig GCodeCompiler::plannerConfig() const {
	motion::PlannerConfig pc;
	pc.maxAccel = config.maxAccel;
	pc.maxVelocity = config.maxVelocitySteps;
	pc.lateralAccel = config.lateralAccel;
	pc.curveWindow = config.curveWindow;
	const double spm = std::max(config.stepsPerMmX, config.stepsPerMmY);
	pc.simplifyTolerance = config.simplifyTolMm * spm;
	pc.cornerRound = config.cornerRoundMm * spm;
	return pc;
}

backlash::AxisPlan GCodeCompiler::planAxis(std::vector<double>& p, const std::vector<double>& s,
	double spm, double gap) const
{
	const double need = backlash::takeupTime(gap, config.takeupVelocity, config.takeupAccel)
		+ config.smoothSec;
	const bool on = gap > 0.0;            // без компенсации вершины не подрезаем
	return backlash::analyze(p, s, config.reversalMinMm * spm,
		on ? config.cornerClipMm * spm : 0.0, on ? config.cornerClipMaxMm * spm : 0.0,
		need * config.glideSpeed, need * config.minWindowSpeed);
}

// Замкнутый контур можно начать с любой точки. Начинаем там, где разворот самый
// "дорогой": тогда его зазор выбирается в воздухе при подходе, без паузы на бумаге.
GCodeCompiler::Stroke GCodeCompiler::chooseStart(const Stroke& in) const {
	const size_t n = in.pts.size();
	if (n < 4 || std::hypot(in.pts[0].x - in.pts[n - 1].x, in.pts[0].y - in.pts[n - 1].y) > 2.0)
		return in;

	const motion::Path path = motion::buildPath(in.pts, in.feed, plannerConfig());
	std::vector<double> px, py;
	for (const auto& p : path.pts) { px.push_back(p.x); py.push_back(p.y); }

	struct Cost { double s; double weight; size_t peak; };
	std::vector<Cost> costs;
	auto collect = [&](std::vector<double>& p, double spm, double backlashMm) {
		const double gap = backlashMm * spm;
		if (gap <= 0.0) return;
		const auto plan = planAxis(p, path.s, spm, gap);
		const double need = backlash::takeupTime(gap, config.takeupVelocity, config.takeupAccel);
		for (const auto& r : plan.reversals) {
			const bool wait = (path.s[r.last] - path.s[r.first]) / need < config.minWindowSpeed;
			costs.push_back({ path.s[r.peak], wait ? need : 0.2 * need, r.peak });
		}
		};
	collect(px, config.stepsPerMmX, config.backlashXMm);
	collect(py, config.stepsPerMmY, config.backlashYMm);

	double best = 0.0;
	size_t peak = 0;
	for (const auto& c : costs) {
		double score = 0.0;
		for (const auto& o : costs) if (std::abs(o.s - c.s) <= 3.0) score += o.weight;
		if (score > best) { best = score; peak = c.peak; }
	}
	if (best <= 0.0) return in;

	size_t j = 0;                            // ближайшая вершина исходного контура
	double nearest = 1e18;
	for (size_t i = 0; i + 1 < n; ++i) {
		const double d = std::hypot(in.pts[i].x - path.pts[peak].x, in.pts[i].y - path.pts[peak].y);
		if (d < nearest) { nearest = d; j = i; }
	}

	Stroke out;
	out.approach = in.approach;
	for (size_t k = 0; k < n; ++k) {
		const size_t i = (j + k) % (n - 1);  // последняя точка совпадает с первой
		out.pts.push_back(in.pts[i]);
		if (k + 1 < n) out.feed.push_back(in.feed[i]);
	}
	return out;
}

// ============================================================
// 2. Штрих: путь -> люфт -> скорости -> траектория моторов
// ============================================================
void GCodeCompiler::drawStroke(const Stroke& input, State& st, MotionProgram& program) const {
	const Stroke stroke = chooseStart(input);
	motion::Path path = motion::buildPath(stroke.pts, stroke.feed, plannerConfig());
	const size_t n = path.size();

	std::vector<double> px(n), py(n);
	for (size_t i = 0; i < n; ++i) { px[i] = path.pts[i].x; py[i] = path.pts[i].y; }

	const double gapX = config.backlashXMm * config.stepsPerMmX;
	const double gapY = config.backlashYMm * config.stepsPerMmY;
	const auto ax = planAxis(px, path.s, config.stepsPerMmX, gapX);
	const auto ay = planAxis(py, path.s, config.stepsPerMmY, gapY);

	// Окно разворота: пока мотор идёт по зазору, перо идёт по другой оси не быстрее,
	// чем нужно, чтобы успеть. Если окно слишком короткое - ждём в крайней точке.
	struct Window { backlash::Reversal r; double gap; double need; bool wait; };
	std::vector<Window> windows;
	auto add = [&](const backlash::AxisPlan& plan, double gap) {
		if (gap <= 0.0) return;
		const double need = backlash::takeupTime(gap, config.takeupVelocity, config.takeupAccel)
			+ config.smoothSec;
		for (const auto& r : plan.reversals) {
			const double cap = (path.s[r.last] - path.s[r.first]) / need;
			const bool wait = cap < config.minWindowSpeed;
			if (wait) path.vmax[r.peak] = 0.0;
			else for (size_t i = r.first; i <= r.last; ++i) path.vmax[i] = std::min(path.vmax[i], cap);
			windows.push_back({ r, gap, need, wait });
		}
		};
	add(ax, gapX);
	add(ay, gapY);

	const auto v = motion::planSpeeds(path, config.maxAccel);
	std::vector<double> dwell(n, 0.0);
	for (const auto& w : windows) {
		double t = 0.0;
		for (size_t i = w.r.first; i <= w.r.last; ++i) {
			t += dwell[i];
			if (i < w.r.last) t += motion::intervalTime(path, v, i, config.maxAccel);
		}
		if (t < w.need - 0.001) {
			dwell[w.r.peak] += w.need - t;
			++program.takeupsWaiting;
		}
		else ++program.takeupsMoving;
	}

	// Подход к началу: зазор выбирается в воздухе, с нужной стороны
	travel(stroke.approach, { px[0], py[0] }, ax.firstDir, ay.firstDir, st, program);
	hold(config.settleSec, program);
	event(EV_PEN_DOWN, program);
	hold(config.penDownSec, program);
	if (n < 2) return;                      // точка

	auto arc = motion::sampleArc(path, v, dwell, config.maxAccel, DT);
	arc = motion::movingAverage(motion::movingAverage(arc, smoothWindow()), smoothWindow());
	const size_t m = arc.size();

	std::vector<double> mx(m), my(m), ox(m, 0.0), oy(m, 0.0);
	const double offX0 = st.motor.x - st.pen.x;
	const double offY0 = st.motor.y - st.pen.y;
	size_t seg = 0;
	for (size_t k = 0; k < m; ++k) {
		while (seg + 2 < n && arc[k] > path.s[seg + 1]) ++seg;
		const double len = path.s[seg + 1] - path.s[seg];
		const double f = std::min(1.0, std::max(0.0, (arc[k] - path.s[seg]) / len));
		mx[k] = px[seg] + (px[seg + 1] - px[seg]) * f + offX0;
		my[k] = py[seg] + (py[seg + 1] - py[seg]) * f + offY0;
	}

	// Добавка на выбор люфта: плавно внутри окна
	auto addTakeup = [&](const Window& w, std::vector<double>& motor, std::vector<double>& part) {
		const auto a = std::lower_bound(arc.begin(), arc.end(), path.s[w.r.first] - 1e-6) - arc.begin();
		const auto b = std::upper_bound(arc.begin(), arc.end(), path.s[w.r.last] + 1e-6) - arc.begin() - 1;
		const double tMin = backlash::takeupTime(w.gap, config.takeupVelocity, config.takeupAccel);
		const double span = std::max(0.0, (b - a) * DT);
		const double dur = std::min(std::max(span, tMin), 1.6 * tMin);
		const double t0 = std::max(0.0, a * DT + (span - dur) / 2.0);
		for (size_t k = 0; k < m; ++k) {
			const double add = w.r.newDir * w.gap * backlash::takeupShape((k * DT - t0) / dur);
			motor[k] += add;
			part[k] += add;
		}
		};
	size_t index = 0;
	const size_t countX = gapX > 0.0 ? ax.reversals.size() : 0;
	for (const auto& w : windows) {
		if (index++ < countX) addTakeup(w, mx, ox);
		else addTakeup(w, my, oy);
	}

	emit(mx, my, ox, oy, config.leadTauSec, st, program);
	st.pen = { px.back(), py.back() };
}

// ============================================================
// 3. Холостой ход. Оси независимы: форма пути в воздухе не важна.
// ============================================================
void GCodeCompiler::travel(const std::vector<motion::Vec2>& path, const motion::Vec2& target,
	int dirX, int dirY, State& st, MotionProgram& program) const
{
	auto axis = [&](double motor, double& pen, double to, double gap, int dir, double approach,
		double motion::Vec2::* coord)
		{
			std::vector<double> way{ motor };
			if (gap <= 0.0) {                    // компенсации нет: всё как написано в G-code
				for (const auto& p : path) way.push_back(p.*coord);
				way.push_back(to);
				pen = to;
				return way;
			}
			if (dir == 0) dir = to > pen + 0.5 ? 1 : to < pen - 0.5 ? -1 : (motor >= pen ? 1 : -1);
			const double end = to + dir * gap / 2.0;
			const bool ready = std::abs(end - motor) < 0.5 && std::abs(to - pen) < 0.5;
			// Чтобы зуб касался с нужной стороны, последний ход должен идти в сторону dir
			if (gap > 0.0 && !ready && (to - pen) * dir < approach)
				way.push_back(to - dir * (gap / 2.0 + approach));
			way.push_back(end);
			pen = to;
			return way;
		};

	const auto wayX = axis(st.motor.x, st.pen.x, target.x, config.backlashXMm * config.stepsPerMmX,
		dirX, config.approachMm * config.stepsPerMmX, &motion::Vec2::x);
	const auto wayY = axis(st.motor.y, st.pen.y, target.y, config.backlashYMm * config.stepsPerMmY,
		dirY, config.approachMm * config.stepsPerMmY, &motion::Vec2::y);
	moveMotors(wayX, wayY, st, program);
}

void GCodeCompiler::moveMotors(const std::vector<double>& wayX, const std::vector<double>& wayY,
	State& st, MotionProgram& program) const
{
	const double v = config.travelVelocity, a = config.travelAccel;
	auto total = [&](const std::vector<double>& way) {
		double t = 0.0;
		for (size_t i = 1; i < way.size(); ++i) t += motion::moveTime(way[i] - way[i - 1], v, a);
		return t;
		};
	const double tx = total(wayX), ty = total(wayY);
	const double T = std::max(tx, ty);

	auto sample = [&](const std::vector<double>& way, double own) {
		std::vector<double> out;
		const size_t n = static_cast<size_t>(std::ceil(T / DT)) + 1;
		for (size_t k = 0; k < n; ++k) {
			double t = T > 0.0 ? k * DT * own / T : 0.0;   // короткая ось идёт медленнее
			double p = way.front();
			for (size_t i = 1; i < way.size(); ++i) {
				const double d = way[i] - way[i - 1];
				const double dur = motion::moveTime(d, v, a);
				if (t < dur) { p = way[i - 1] + d * motion::moveFraction(d, v, a, t); break; }
				t -= dur;
				p = way[i];
			}
			out.push_back(p);
		}
		out.back() = way.back();
		return motion::movingAverage(motion::movingAverage(out, smoothWindow()), smoothWindow());
		};

	// Без упреждения: в конце переезда мотор не должен перелетать, иначе зуб
	// отойдёт от нужной стороны. Догнать он успевает за settleSec + penDownSec.
	emit(sample(wayX, tx), sample(wayY, ty), {}, {}, 0.0, st, program);
}

// ============================================================
// 4. Траектория (шаг DT) -> записи по 10 мс с упреждением
// ============================================================
void GCodeCompiler::emit(const std::vector<double>& mx, const std::vector<double>& my,
	const std::vector<double>& ox, const std::vector<double>& oy,
	double leadSec, State& st, MotionProgram& program) const
{
	if (mx.empty()) return;
	const size_t last = mx.size() - 1;

	auto push = [&](double x, double y) {
		const int32_t dx = std::min(127, std::max(-127, static_cast<int32_t>(std::lround(x)) - st.sentX));
		const int32_t dy = std::min(127, std::max(-127, static_cast<int32_t>(std::lround(y)) - st.sentY));
		program.stream.push_back(static_cast<uint8_t>(static_cast<int8_t>(dx)));
		program.stream.push_back(static_cast<uint8_t>(static_cast<int8_t>(dy)));
		st.sentX += dx;
		st.sentY += dy;
		};

	for (size_t k = DECIM; ; k += DECIM) {
		const size_t i = std::min(k, last);
		const size_t lo = i > DECIM ? i - DECIM : 0;
		const size_t hi = std::min(i + DECIM, last);
		const double span = (hi - lo) * DT;
		auto ahead = [&](const std::vector<double>& m, const std::vector<double>& part) {
			if (hi == lo) return m[i];
			double value = m[i] + leadSec * (m[hi] - m[lo]) / span;
			if (!part.empty())
				value -= (leadSec - config.takeupLeadSec) * (part[hi] - part[lo]) / span;
			return value;
			};
		push(ahead(mx, ox), ahead(my, oy));
		if (i == last) break;
	}
	const auto endX = static_cast<int32_t>(std::lround(mx.back()));
	const auto endY = static_cast<int32_t>(std::lround(my.back()));
	while (st.sentX != endX || st.sentY != endY) push(mx.back(), my.back());

	st.motor = { mx.back(), my.back() };
}
