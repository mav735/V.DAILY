"""GigaAM wrapper for server.py: bytes in, (text, seconds) out."""

import tempfile

import numpy as np
import soundfile as sf
import torch

import gigaam
from gigaam.preprocess import load_audio
from gigaam.vad_utils import get_vad_model

from errors import AudioTooLong, BadAudio

SAMPLE_RATE = 16000
# GigaAM's plain transcribe() refuses more than 30 s; longer audio is cut at
# pauses by GigaAM's own VAD (transcribe_longform). 25 s leaves a margin.
SHORT_SECONDS = 25.0
# Shorter than this is a mis-tap, not speech.
MIN_SECONDS = 0.3


class GigaAMRecognizer:
    def __init__(self, model_name, threads, max_seconds):
        torch.set_num_threads(threads)
        self._model = gigaam.load_model(model_name, device="cpu")
        self._max_seconds = max_seconds
        get_vad_model(self._model._device)  # cached by GigaAM; load it now, not on the first long message
        # The first inference is slow (allocations, kernel selection): do it before serving.
        with tempfile.NamedTemporaryFile(suffix=".wav") as f:
            sf.write(f.name, np.zeros(SAMPLE_RATE, dtype=np.float32), SAMPLE_RATE)
            self._model.transcribe(f.name)

    def transcribe(self, audio: bytes):
        with tempfile.NamedTemporaryFile(suffix=".audio") as f:
            f.write(audio)
            f.flush()
            try:
                samples = load_audio(f.name)
            except RuntimeError as e:  # ffmpeg failed
                raise BadAudio() from e
            seconds = samples.numel() / SAMPLE_RATE
            if seconds > self._max_seconds:
                raise AudioTooLong(f"{seconds:.1f}")
            if seconds < MIN_SECONDS:
                return "", seconds
            if seconds <= SHORT_SECONDS:
                result = self._model.transcribe(f.name)
            else:
                result = self._model.transcribe_longform(f.name)
        return text_of(result).strip(), seconds


def text_of(result):
    """The punctuated ("e2e") head of a v4 result; plain results are used as is."""
    if isinstance(result, dict):
        result = result.get("e2e") or next(iter(result.values()))
    if hasattr(result, "segments"):
        return " ".join(s.text.strip() for s in result.segments if s.text.strip())
    return result.text
