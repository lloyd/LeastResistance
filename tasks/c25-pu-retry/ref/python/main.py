import sys

import pulse

TRIES = 3
EVERYTHING = 2**62


def main():
    client = pulse.connect()
    out = []

    def handler_for(box):
        def handler(ev):
            ok = ev.value >= 0
            out.append(f"got {box[0]} {ev.id} {ev.value} {'ok' if ok else 'fail'}")
            return ok
        return handler

    def retried(fn):
        for k in range(1, TRIES + 1):
            try:
                return fn(), k
            except pulse.Retryable:
                if k == TRIES:
                    raise
        raise AssertionError("unreachable")

    for line in sys.stdin.read().splitlines():
        f = line.split()
        if not f:
            continue
        op, a = f[0], f[1:]
        try:
            if op == "watch":
                box = [0]
                handler = handler_for(box)
                box[0] = client.@@pu_subscribe(«a[0], handler»)
                out.append(f"watching {a[0]} as {box[0]}")
            elif op == "attach":
                sub = int(a[0])
                handler = handler_for([sub])
                out.append(f"attached {sub} handled {client.@@pu_attach(«sub, handler»)}")
            elif op == "detach":
                client.@@pu_detach(«int(a[0])»)
                out.append(f"detached {a[0]}")
            elif op == "status":
                sub = int(a[0])
                target = client.@@pu_target(«sub»)
                state = "attached" if client.@@pu_attached(«sub») else "detached"
                out.append(f"{sub} on {target} {state}")
            elif op == "publish":
                source, value = a[0], int(a[1])
                eid, k = retried(lambda source=source, value=value: client.@@pu_publish(«source, value»))
                out.append(f"published {eid} tries {k}")
            elif op == "at":
                client.@@pu_schedule(«a[0], int(a[1]), int(a[2])»)
                out.append("scheduled")
            elif op == "cancel":
                out.append(f"cancelled {client.@@pu_cancel_scheduled(«a[0], int(a[1])»)}")
            elif op == "run":
                out.append(f"emitted {client.@@pu_advance(«int(a[0])»)}")
            elif op == "next":
                try:
                    out.append(f"next {client.@@pu_next_due()}")
                except pulse.NotFound:
                    out.append("next none")
            elif op == "now":
                out.append(f"now {client.@@pu_now()}")
            elif op == "redrive":
                sub = int(a[0])
                moved, k = retried(lambda sub=sub: client.@@pu_redrive(«sub»))
                out.append(f"redriven {sub} moved {moved} tries {k}")
            elif op == "nack":
                client.@@pu_nack(«int(a[0]), int(a[1])»)
                out.append("nacked")
            elif op == "ack":
                out.append(f"acked {client.@@pu_ack(«int(a[0]), EVERYTHING»)}")
        except pulse.Retryable:
            out.append(f"gave up after {TRIES} tries")
        except pulse.Error as e:
            out.append(f"error {e.kind}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
