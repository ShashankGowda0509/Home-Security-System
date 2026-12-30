"""Create a private installation configuration without printing secrets."""
from pathlib import Path
from getpass import getpass
from secrets import token_bytes

def row(data):
    return "{" + ",".join(map(str, data)) + "}"

def main():
    addresses = [bytes.fromhex(input(f"{name} station MAC: ").strip().replace(":", ""))
                 for name in ("Outside", "Door", "Hub")]
    if len(set(addresses)) != 3 or any(len(a) != 6 or a[0] & 1 or not any(a) for a in addresses):
        raise SystemExit("Expected three distinct unicast MAC addresses.")
    channel = int(input("Fixed Wi-Fi channel (1-11): "))
    pin = getpass("New six-digit entry code: ")
    if channel not in range(1, 12) or not (len(pin) == 6 and pin.isascii() and pin.isdigit()):
        raise SystemExit("Invalid channel or code.")
    if pin != getpass("Confirm code: "):
        raise SystemExit("Codes differ.")
    with (Path(__file__).parent / 'include/secrets.h').open('x') as output:
        print('#pragma once', file=output)
        print('constexpr uint8_t peers[3][6] = {' + ','.join(map(row, addresses)) + '};', file=output)
        outside, door, pmk = (row(token_bytes(16)) for _ in range(3))
        print('constexpr uint8_t keys[3][16] = {', file=output)
        print('#ifdef DOOR_NODE', '{} ,', '#else', outside + ',', '#endif', sep='\n', file=output)
        print('#ifdef OUTSIDE_NODE', '{} ,', '#else', door + ',', '#endif', sep='\n', file=output)
        print(pmk + '};', file=output)
        print(f'constexpr int channel = {channel};', file=output)
        print('#if !defined(OUTSIDE_NODE) && !defined(DOOR_NODE)', file=output)
        print(f'constexpr char passcode[] = "{pin}";', file=output)
        print(f'constexpr char panelPassword[] = "{token_bytes(12).hex()}";', file=output)
        print('#endif', file=output)
        print('#define ENABLE_VISION 0', file=output)

if __name__ == '__main__':
    main()
