"""FastAPI bridge: PostgreSQL CDR → Grafana + WebSocket live feed."""
from contextlib import asynccontextmanager
from fastapi import FastAPI, WebSocket, WebSocketDisconnect
from fastapi.middleware.cors import CORSMiddleware
import asyncpg
import json
import os
import asyncio

DB_URL = os.getenv("DATABASE_URL", "postgresql://siprtp:siprtp@postgres:5432/siprtp")
pool: asyncpg.Pool | None = None

@asynccontextmanager
async def lifespan(app: FastAPI):
    global pool
    pool = await asyncpg.create_pool(DB_URL, min_size=2, max_size=10)
    yield
    await pool.close()

app = FastAPI(title="siprtp-probe API", lifespan=lifespan)
app.add_middleware(CORSMiddleware, allow_origins=["*"], allow_methods=["*"], allow_headers=["*"])

@app.get("/health")
async def health():
    return {"status": "ok", "db": pool is not None}

@app.get("/calls")
async def list_calls(limit: int = 100, offset: int = 0):
    async with pool.acquire() as conn:
        rows = await conn.fetch(
            "SELECT call_id, invite_ts, answer_ts, setup_ms, answered, created_at "
            "FROM calls ORDER BY created_at DESC LIMIT $1 OFFSET $2",
            limit, offset,
        )
    return [dict(r) for r in rows]

@app.get("/streams")
async def list_streams(call_id: str | None = None, limit: int = 100):
    async with pool.acquire() as conn:
        if call_id:
            rows = await conn.fetch(
                "SELECT ssrc, call_id, received, lost, duplicates, jitter_ms, clock_hz, codec "
                "FROM rtp_streams WHERE call_id = $1 ORDER BY created_at DESC LIMIT $2",
                call_id, limit,
            )
        else:
            rows = await conn.fetch(
                "SELECT ssrc, call_id, received, lost, duplicates, jitter_ms, clock_hz, codec "
                "FROM rtp_streams ORDER BY created_at DESC LIMIT $1",
                limit,
            )
    return [dict(r) for r in rows]

@app.get("/stats")
async def stats():
    async with pool.acquire() as conn:
        total_calls = await conn.fetchval("SELECT COUNT(*) FROM calls")
        answered = await conn.fetchval("SELECT COUNT(*) FROM calls WHERE answered = true")
        avg_setup = await conn.fetchval("SELECT AVG(setup_ms) FROM calls WHERE answered = true")
        p95_setup = await conn.fetchval(
            "SELECT PERCENTILE_CONT(0.95) WITHIN GROUP (ORDER BY setup_ms) FROM calls WHERE answered = true"
        )
        total_streams = await conn.fetchval("SELECT COUNT(*) FROM rtp_streams")
        avg_jitter = await conn.fetchval("SELECT AVG(jitter_ms) FROM rtp_streams")
    return {
        "total_calls": total_calls,
        "answered": answered,
        "avg_setup_ms": round(avg_setup or 0, 2),
        "p95_setup_ms": round(p95_setup or 0, 2),
        "total_streams": total_streams,
        "avg_jitter_ms": round(avg_jitter or 0, 3),
    }

@app.websocket("/ws/live")
async def ws_live(ws: WebSocket):
    await ws.accept()
    try:
        while True:
            async with pool.acquire() as conn:
                rows = await conn.fetch(
                    "SELECT call_id, setup_ms, answered, created_at FROM calls "
                    "ORDER BY created_at DESC LIMIT 20"
                )
            await ws.send_json([dict(r) for r in rows])
            await asyncio.sleep(2)
    except WebSocketDisconnect:
        pass
