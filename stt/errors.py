"""Recognition outcomes server.py turns into HTTP errors (shared with recognizer.py)."""


class BadAudio(Exception):
    """ffmpeg could not decode the upload."""


class AudioTooLong(Exception):
    """The decoded audio is longer than allowed."""
