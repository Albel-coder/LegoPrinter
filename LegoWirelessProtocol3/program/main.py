# Plotter: the hub merely executes a pre-calculated path.
# Speeds, accelerations, ramps, backlash, look-ahead, and pauses during motion are all calculated by the host.
from pybricks.hubs import TechnicHub
from pybricks.pupdevices import Motor
from pybricks.parameters import Port, Stop, Color
from pybricks.tools import multitask, run_task, wait, StopWatch
import usys
import uselect
from ustruct import unpack_from
from micropython import kbd_intr
import gc

kbd_intr(-1)
gc.collect()

VERSION = 2
CAP = 4096              # of 2-byte records = 40, including movement
REC_MS = 10             # duration of a single recording
TICK_MS = 4             # how often we update the goal within an entry
MAX_LAG_MS = 30         # if we’ve fallen further behind, we extend the timeframe—we don’t cut the path short
SETTLE_TIMEOUT_MS = 250
Z_SPEED = 400

CMD_START, CMD_DATA = 0x10, 0x11
EVENT = 0x80            # first byte of the event record (dx = -128)
PEN_UP, PEN_DOWN, SYNC, END = 1, 2, 3, 4

hub = TechnicHub()
hub.light.on(Color.GREEN)
clock = StopWatch()

motor_x = Motor(Port.A)
motor_y = Motor(Port.B)
motor_z = Motor(Port.C)
motor_x.control.limits(speed=2000, acceleration=6000)
motor_y.control.limits(speed=2000, acceleration=6000)
motor_z.control.limits(speed=600, acceleration=2000)
motor_x.reset_angle(0)
motor_y.reset_angle(0)
motor_z.reset_angle(0)

buf = bytearray(CAP * 2)
received = 0            # total records accepted
consumed = 0            # total records processed
job = 0                 # task number, increments with each START
running = False
end_seen = False
expect_seq = 0
start_threshold = 800
sync_tol = 6
z_up, z_down = 90, 0

poll = uselect.poll()
poll.register(usys.stdin, uselect.POLLIN)


def say(line):
    usys.stdout.write(line + "\n")


def handle(pkt):
    global received, consumed, job, running, end_seen, expect_seq
    global start_threshold, sync_tol, z_up, z_down

    if pkt[0] == CMD_START:
        ver, up, down, thr, tol = unpack_from('<BhhHH', pkt, 1)
        if ver != VERSION:
            say("E version")
            return
        z_up, z_down, sync_tol = up, down, tol
        start_threshold = min(thr, CAP // 2)
        received = consumed = expect_seq = 0
        end_seen = False
        running = True
        job += 1
        say("R %d %d" % (VERSION, CAP))
        return

    seq, count = pkt[1], pkt[2]
    if seq != expect_seq:
        if seq != (expect_seq - 1) & 255:   # silently ignore any retransmission of an already received packet
            say("E seq")
        return
    if received - consumed + count > CAP:
        say("E overflow")
        return
    for k in range(count):
        i = (received % CAP) * 2
        a = pkt[3 + 2 * k]
        b = pkt[4 + 2 * k]
        buf[i] = a
        buf[i + 1] = b
        received += 1
        if a == EVENT and b == END:
            end_seen = True
    expect_seq = (expect_seq + 1) & 255


async def receiver():
    pkt = bytearray(160)
    n = 0
    need = 0
    burst = 0
    say("receiver ready, stream v%d" % VERSION)
    while True:
        if not poll.poll(0):
            await wait(2)
            continue
        pkt[n] = usys.stdin.buffer.read(1)[0]
        n += 1
        if n == 1:
            if pkt[0] == CMD_START:
                need = 10
            elif pkt[0] == CMD_DATA:
                need = 3
            else:
                say("E byte")
                n = 0
        elif n == 3 and pkt[0] == CMD_DATA:
            need = 3 + 2 * pkt[2]
            if need > len(pkt):
                say("E length")
                n = 0
        if n and n == need:
            handle(pkt)
            n = 0
        burst += 1
        if burst >= 32:
            burst = 0
            await wait(1)


async def reporter():
    # Cumulative acknowledgment: a lost or split message does not break the stream
    while True:
        if running:
            say("A %d" % consumed)
        await wait(200)


async def settle(x, y):
    # It comes out as soon as the motors are in place
    start = clock.time()
    while abs(x - motor_x.angle()) > sync_tol or abs(y - motor_y.angle()) > sync_tol:
        if clock.time() - start > SETTLE_TIMEOUT_MS:
            say("S %d %d" % (x - motor_x.angle(), y - motor_y.angle()))
            return
        motor_x.track_target(x)
        motor_y.track_target(y)
        await wait(4)


def pen(angle):
    # No waiting: the time for move Z has already been factored into the stream by the host
    motor_z.run_target(Z_SPEED, angle, then=Stop.HOLD, wait=False)


async def executor():
    global consumed, running
    x = 0
    y = 0
    while True:
        if not running:
            await wait(10)
            continue

        my_job = job
        # The trajectory begins at the motors' zero position
        if x or y:
            await motor_x.run_target(600, 0)
            await motor_y.run_target(600, 0)
            x = y = 0
        gc.collect()

        need = start_threshold
        ready = False
        t0 = 0                              # start time of the current record

        while my_job == job:
            avail = received - consumed
            if not ready:
                if avail >= need or (end_seen and avail):
                    ready = True
                    t0 = clock.time()
                else:
                    await wait(5)
                continue
            if not avail:
                say("U %d" % consumed)      # buffer emptied: rebuilding the reserve
                need = 200
                ready = False
                continue

            i = (consumed % CAP) * 2
            a = buf[i]
            b = buf[i + 1]

            if a == EVENT:
                consumed += 1
                if b == PEN_UP:
                    pen(z_up)
                elif b == PEN_DOWN:
                    # Insurance: usually the motors are already on-site, so there’s no waiting around
                    if abs(x - motor_x.angle()) > sync_tol or abs(y - motor_y.angle()) > sync_tol:
                        await settle(x, y)
                        t0 = clock.time()
                    pen(z_down)
                elif b == SYNC:
                    await settle(x, y)
                    t0 = clock.time()
                elif b == END:
                    await settle(x, y)
                    say("A %d" % consumed)
                    say("DONE")
                    running = False
                    break
                continue

            if a > 127:
                a -= 256
            if b > 127:
                b -= 256

            # The target is acquired on a clock-based schedule: delays from BLE reception do not accumulate into jerky movements
            elapsed = clock.time() - t0
            if elapsed >= REC_MS:
                x += a
                y += b
                consumed += 1
                t0 += REC_MS
                if elapsed > REC_MS + MAX_LAG_MS:
                    t0 = clock.time()
                continue

            motor_x.track_target(x + a * elapsed // REC_MS)
            motor_y.track_target(y + b * elapsed // REC_MS)
            await wait(TICK_MS)


async def main():
    try:
        await multitask(receiver(), executor(), reporter())
    except Exception as e:
        say("E crash " + str(e))
        motor_x.stop()
        motor_y.stop()
        hub.light.on(Color.RED)
        while True:
            await wait(100)


run_task(main())
