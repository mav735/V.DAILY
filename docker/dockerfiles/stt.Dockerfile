# Speech recognition service (stt/): GigaAM v4 RNNT on the CPU. The model
# weights are downloaded at build time, so the container starts offline.
FROM python:3.12-slim

RUN apt-get update \
 && apt-get install -y --no-install-recommends ffmpeg git ca-certificates \
 && rm -rf /var/lib/apt/lists/*

RUN pip install --no-cache-dir torch==2.15.0 torchaudio==2.11.1 --index-url https://download.pytorch.org/whl/cpu

# GigaAM has no release on PyPI: pin the commit that was benchmarked.
ARG GIGAAM_COMMIT=323ca6982c2238f9a7dd728e769dce09e1bcb908
RUN pip install --no-cache-dir "gigaam @ git+https://github.com/salute-developers/GigaAM@${GIGAAM_COMMIT}" \
 && apt-get purge -y git && apt-get autoremove -y

RUN useradd --create-home --uid 10001 stt
USER stt
ARG STT_MODEL=v4_rnnt
RUN python -c "import gigaam; gigaam.load_model('${STT_MODEL}', device='cpu'); gigaam.load_model('vad', device='cpu')"

WORKDIR /app
COPY stt/errors.py stt/recognizer.py stt/server.py ./
ENV PYTHONUNBUFFERED=1 PYTHONDONTWRITEBYTECODE=1 STT_MODEL=${STT_MODEL}
EXPOSE 8000
CMD ["python", "server.py"]
