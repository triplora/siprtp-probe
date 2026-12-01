CREATE TABLE IF NOT EXISTS calls (
    call_id       TEXT PRIMARY KEY,
    invite_ts     DOUBLE PRECISION NOT NULL,
    answer_ts     DOUBLE PRECISION,
    setup_ms      DOUBLE PRECISION,
    answered      BOOLEAN NOT NULL DEFAULT FALSE,
    created_at    TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS rtp_streams (
    ssrc          BIGINT NOT NULL,
    call_id       TEXT NOT NULL REFERENCES calls(call_id) ON DELETE CASCADE,
    received      BIGINT NOT NULL DEFAULT 0,
    lost          BIGINT NOT NULL DEFAULT 0,
    duplicates    BIGINT NOT NULL DEFAULT 0,
    jitter_ms     DOUBLE PRECISION NOT NULL DEFAULT 0.0,
    clock_hz      INTEGER NOT NULL DEFAULT 8000,
    codec         TEXT,
    created_at    TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    PRIMARY KEY (ssrc, call_id)
);

CREATE INDEX IF NOT EXISTS idx_calls_created ON calls(created_at);
CREATE INDEX IF NOT EXISTS idx_rtp_call ON rtp_streams(call_id);
