# Плоттер: хаб только воспроизводит готовую траекторию.
# Скорости, разгоны, углы, люфт, упреждение считает хост.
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

VERSION = 1
CAP = 4096              # записей по 2 байта = 40 с движения
HALF_MS = 5             # запись длится 10 мс, цель обновляется каждые 5 мс
SETTLE_TIMEOUT_MS = 400
Z_SPEED = 400
Z_TIMEOUT_MS = 1500

CMD_START, CMD_DATA = 0x10, 0x11
EVENT = 0x80            # первый байт записи-события (dx = -128)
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
received = 0            # всего записей принято
consumed = 0            # всего записей исполнено
job = 0                 # номер задания, растёт на каждый START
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
        if seq != (expect_seq - 1) & 255:   # повтор уже принятого пакета молча игнорируем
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
    # Накопительное подтверждение: потерянное или разрезанное сообщение не ломает поток
    while True:
        if running:
            say("A %d" % consumed)
        await wait(200)


async def settle(x, y):
    # Выходит сразу, как только моторы на месте
    start = clock.time()
    while abs(x - motor_x.angle()) > sync_tol or abs(y - motor_y.angle()) > sync_tol:
        if clock.time() - start > SETTLE_TIMEOUT_MS:
            say("S %d %d" % (x - motor_x.angle(), y - motor_y.angle()))
            return
        motor_x.track_target(x)
        motor_y.track_target(y)
        await wait(4)


async def pen(angle):
    motor_z.run_target(Z_SPEED, angle, then=Stop.HOLD, wait=False)
    start = clock.time()
    await wait(10)
    while not motor_z.done():
        if clock.time() - start > Z_TIMEOUT_MS:
            motor_z.stop()
            say("Z_TIMEOUT %d" % angle)
            return
        await wait(5)


async def executor():
    global consumed, running
    x = 0
    y = 0
    while True:
        if not running:
            await wait(10)
            continue

        my_job = job
        # Траектория начинается в нуле моторов
        if x or y:
            await motor_x.run_target(600, 0)
            await motor_y.run_target(600, 0)
            x = y = 0

        need = start_threshold
        ready = False
        t = 0

        while my_job == job:
            avail = received - consumed
            if not ready:
                if avail >= need or (end_seen and avail):
                    ready = True
                    t = clock.time()
                else:
                    await wait(5)
                continue
            if not avail:
                say("U %d" % consumed)      # буфер опустел: набираем запас заново
                need = 200
                ready = False
                continue

            i = (consumed % CAP) * 2
            a = buf[i]
            b = buf[i + 1]
            consumed += 1

            if a == EVENT:
                await settle(x, y)
                if b == PEN_UP:
                    await pen(z_up)
                elif b == PEN_DOWN:
                    await pen(z_down)
                elif b == END:
                    say("A %d" % consumed)
                    say("DONE")
                    running = False
                    break
                t = clock.time()
                continue

            if a > 127:
                a -= 256
            if b > 127:
                b -= 256

            motor_x.track_target(x + (a >> 1))
            motor_y.track_target(y + (b >> 1))
            t += HALF_MS
            d = t - clock.time()
            await wait(d if d > 0 else 1)

            x += a
            y += b
            motor_x.track_target(x)
            motor_y.track_target(y)
            t += HALF_MS
            d = t - clock.time()
            if d < -30:                     # сильно опоздали: растягиваем время, путь не режем
                t = clock.time()
            await wait(d if d > 0 else 1)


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
