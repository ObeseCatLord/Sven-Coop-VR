"""Verify that the isolated Sven LAN server answers the start of sign-on."""

import os
import re
import socket
import sys
import time


def verify(port):
    header = b"\xff" * 4
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as client:
        client.connect(("127.0.0.1", port))
        client.settimeout(0.25)
        deadline = time.monotonic() + 5
        while True:
            client.send(header + b"i")
            try:
                ping = client.recv(512)
            except TimeoutError:
                if time.monotonic() < deadline:
                    continue
                raise RuntimeError("server did not answer the LAN ping") from None
            if ping != header + b"j\0":
                raise RuntimeError("server returned an unexpected LAN ping reply")
            break

        client.send(header + b"getchallenge steam\n")
        deadline = time.monotonic() + 2
        while time.monotonic() < deadline:
            try:
                reply = client.recv(512)
            except TimeoutError:
                continue
            if reply == ping:
                continue  # A reply to an earlier retry may still be queued.
            # Sven 5.26 returns the challenge followed by auth protocol 3
            # and the Steam server identity, even on a private LAN.
            if not reply.startswith(header) or not re.fullmatch(
                rb"A[0-9a-fA-F]{8} -?[0-9]{1,10} 3 [0-9]{1,20}m [01]\n\0",
                reply[len(header):],
            ):
                raise RuntimeError("server did not advertise Steam sign-on in its challenge reply")
            return
        raise RuntimeError("server did not answer the Steam sign-on challenge")


if __name__ == "__main__":
    if not os.environ.get("SVENVR_TEST_OUTPUT") or len(sys.argv) != 2:
        sys.exit("Run the stock endpoint check inside the isolated test runner.")
    try:
        verify(int(sys.argv[1]))
    except (OSError, RuntimeError, ValueError) as error:
        sys.exit(f"Sven LAN endpoint failed: {error}")
    print("Stock Sven answered the LAN ping and Steam sign-on challenge over UDP.")
