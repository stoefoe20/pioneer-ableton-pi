"""The small subset of OSC used by Open Beat Control 0.1.1."""
import struct


def _string(text):
    raw = text.encode("utf-8")
    return raw + bytes(4 - len(raw) % 4)


def message(path, *args):
    tags, data = ",", bytearray()
    for arg in args:
        if isinstance(arg, str):
            tags += "s"
            data += _string(arg)
        elif type(arg) is int:
            tags += "i"
            data += struct.pack(">i", arg)
        else:
            raise TypeError("Only strings and 32-bit integers can be sent")
    return _string(path) + _string(tags) + data


def decode(raw):
    pos = 0

    def string():
        nonlocal pos
        end = raw.index(b"\0", pos)
        result = raw[pos:end].decode("utf-8")
        pos = (end + 4) & ~3
        if pos > len(raw):
            raise ValueError("Incomplete string")
        return result

    path, tags = string(), string()
    if not path.startswith("/") or not tags.startswith(","):
        raise ValueError("Expected one OSC message")
    args = []
    for tag in tags[1:]:
        if tag == "s":
            args.append(string())
        elif tag in "ifhd":
            args.append(struct.unpack_from(">" + tag, raw, pos)[0])
            pos += struct.calcsize(">" + tag)
        else:
            raise ValueError("Unsupported type")
    if pos != len(raw):
        raise ValueError("Trailing bytes")
    return path, args
