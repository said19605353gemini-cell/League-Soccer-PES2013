import { DurableObject } from "cloudflare:workers";

export interface Env {
  LOBBY_DIRECTORY: DurableObjectNamespace<LobbyDirectory>;
  MATCH_ROOM: DurableObjectNamespace<MatchRoom>;
  TURN_KEY_ID?: string;
  TURN_KEY_API_TOKEN?: string;
}

export interface RoomSummary {
  roomKey: string;
  roomName: string;
  hostName: string;
  hasPassword: boolean;
  version: string;
  playerCount: number;
  status: string;
  updatedAtMs: number;
}

interface StoredRoomState {
  roomKey: string;
  roomName: string;
  hostName: string;
  guestName: string;
  version: string;
  status: string;
  hostTeamId: number;
  guestTeamId: number;
  hostSdpOffer: string;
  guestSdpAnswer: string;
  updatedAtMs: number;
}

const ROOM_TTL_MS = 15 * 60 * 1000;
const KEY_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

function generateRoomKey(): string {
  const bytes = new Uint8Array(6);
  crypto.getRandomValues(bytes);
  let out = "LS-";
  for (let i = 0; i < 6; i++) {
    out += KEY_ALPHABET[bytes[i] % KEY_ALPHABET.length];
  }
  return out;
}

function corsHeaders(origin?: string | null): Record<string, string> {
  return {
    "Access-Control-Allow-Origin": origin || "*",
    "Access-Control-Allow-Methods": "GET, POST, DELETE, OPTIONS",
    "Access-Control-Allow-Headers": "Content-Type, Authorization",
    "Cache-Control": "no-store",
  };
}

function jsonResponse(data: unknown, status = 200, origin?: string | null): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      ...corsHeaders(origin),
    },
  });
}

function structuredLog(level: "info" | "warn" | "error", event: string, detail: Record<string, unknown>): void {
  const payload = JSON.stringify({
    ts: new Date().toISOString(),
    level,
    event,
    ...detail,
  });
  if (level === "error") {
    console.error(payload);
  } else if (level === "warn") {
    console.warn(payload);
  } else {
    console.log(payload);
  }
}

export class LobbyDirectory extends DurableObject<Env> {
  constructor(ctx: DurableObjectState, env: Env) {
    super(ctx, env);
    ctx.blockConcurrencyWhile(async () => {
      this.ctx.storage.sql.exec(`
        CREATE TABLE IF NOT EXISTS rooms (
          room_key TEXT PRIMARY KEY,
          room_name TEXT NOT NULL,
          host_name TEXT NOT NULL,
          has_password INTEGER NOT NULL DEFAULT 0,
          version TEXT NOT NULL DEFAULT '0.7.0',
          player_count INTEGER NOT NULL DEFAULT 1,
          status TEXT NOT NULL DEFAULT 'waiting',
          updated_at_ms INTEGER NOT NULL
        )
      `);
    });
  }

  private pruneExpired(): number {
    const cutoff = Date.now() - ROOM_TTL_MS;
    this.ctx.storage.sql.exec("DELETE FROM rooms WHERE updated_at_ms < ?", cutoff);
    const row = this.ctx.storage.sql.exec<{ cnt: number }>("SELECT COUNT(*) AS cnt FROM rooms").one();
    return row.cnt;
  }

  async listRooms(): Promise<RoomSummary[]> {
    this.pruneExpired();
    const rows = this.ctx.storage.sql
      .exec<{
        room_key: string;
        room_name: string;
        host_name: string;
        has_password: number;
        version: string;
        player_count: number;
        status: string;
        updated_at_ms: number;
      }>("SELECT * FROM rooms WHERE status != 'closed' ORDER BY updated_at_ms DESC LIMIT 50")
      .toArray();
    return rows.map((r) => ({
      roomKey: r.room_key,
      roomName: r.room_name,
      hostName: r.host_name,
      hasPassword: r.has_password !== 0,
      version: r.version,
      playerCount: r.player_count,
      status: r.status,
      updatedAtMs: r.updated_at_ms,
    }));
  }

  async upsertRoom(summary: RoomSummary): Promise<void> {
    this.ctx.storage.sql.exec(
      `INSERT INTO rooms (room_key, room_name, host_name, has_password, version, player_count, status, updated_at_ms)
       VALUES (?, ?, ?, ?, ?, ?, ?, ?)
       ON CONFLICT(room_key) DO UPDATE SET
         room_name = excluded.room_name,
         host_name = excluded.host_name,
         has_password = excluded.has_password,
         version = excluded.version,
         player_count = excluded.player_count,
         status = excluded.status,
         updated_at_ms = excluded.updated_at_ms`,
      summary.roomKey,
      summary.roomName,
      summary.hostName,
      summary.hasPassword ? 1 : 0,
      summary.version || "0.7.0",
      summary.playerCount,
      summary.status,
      summary.updatedAtMs
    );
    await this.ctx.storage.setAlarm(Date.now() + 60_000);
  }

  async removeRoom(roomKey: string): Promise<void> {
    this.ctx.storage.sql.exec("DELETE FROM rooms WHERE room_key = ?", roomKey);
  }

  async alarm(): Promise<void> {
    const remaining = this.pruneExpired();
    if (remaining > 0) {
      await this.ctx.storage.setAlarm(Date.now() + 60_000);
    }
  }
}

export class MatchRoom extends DurableObject<Env> {
  private roomState: StoredRoomState | null = null;

  constructor(ctx: DurableObjectState, env: Env) {
    super(ctx, env);
    ctx.blockConcurrencyWhile(async () => {
      const saved = await this.ctx.storage.get<StoredRoomState>("room_state");
      if (saved) {
        this.roomState = saved;
      }
    });
  }

  async fetch(request: Request): Promise<Response> {
    const url = new URL(request.url);
    if (request.headers.get("Upgrade") === "websocket") {
      const role = url.searchParams.get("role") === "guest" ? "guest" : "host";
      const pair = new WebSocketPair();
      const client = pair[0];
      const server = pair[1];
      this.ctx.acceptWebSocket(server, [role]);

      if (this.roomState) {
        server.send(JSON.stringify({ type: "room_state", state: this.roomState }));
      }
      structuredLog("info", "ws_connected", {
        roomKey: this.roomState?.roomKey || url.pathname,
        role,
        peers: this.ctx.getWebSockets().length,
      });
      return new Response(null, { status: 101, webSocket: client });
    }

    if (request.method === "GET") {
      return jsonResponse({ state: this.roomState }, this.roomState ? 200 : 404);
    }
    return jsonResponse({ error: "Method not allowed" }, 405);
  }

  async initializeRoom(state: StoredRoomState): Promise<void> {
    await this.ctx.storage.put("room_state", state);
    this.roomState = state;
    await this.ctx.storage.setAlarm(Date.now() + ROOM_TTL_MS);
  }

  async webSocketMessage(ws: WebSocket, message: string | ArrayBuffer): Promise<void> {
    if (typeof message !== "string") {
      // Binary P2P fallback relay when symmetric NAT blocks direct WebRTC without TURN
      for (const peer of this.ctx.getWebSockets()) {
        if (peer !== ws) {
          try {
            peer.send(message);
          } catch (_) {}
        }
      }
      return;
    }

    let msg: Record<string, unknown>;
    try {
      msg = JSON.parse(message) as Record<string, unknown>;
    } catch (_) {
      ws.send(JSON.stringify({ type: "error", error: "invalid_json" }));
      return;
    }

    const msgType = typeof msg.type === "string" ? msg.type : "";
    if (msgType === "ping") {
      ws.send(JSON.stringify({ type: "pong", ts: Date.now() }));
      return;
    }

    if (this.roomState && msgType === "state_patch") {
      const next: StoredRoomState = {
        ...this.roomState,
        status: typeof msg.status === "string" ? msg.status : this.roomState.status,
        guestName: typeof msg.guestName === "string" ? msg.guestName : this.roomState.guestName,
        hostTeamId: typeof msg.hostTeamId === "number" ? msg.hostTeamId : this.roomState.hostTeamId,
        guestTeamId: typeof msg.guestTeamId === "number" ? msg.guestTeamId : this.roomState.guestTeamId,
        hostSdpOffer: typeof msg.hostSdpOffer === "string" ? msg.hostSdpOffer : this.roomState.hostSdpOffer,
        guestSdpAnswer: typeof msg.guestSdpAnswer === "string" ? msg.guestSdpAnswer : this.roomState.guestSdpAnswer,
        updatedAtMs: Date.now(),
      };
      await this.ctx.storage.put("room_state", next);
      this.roomState = next;
    }

    const broadcast = JSON.stringify(msg);
    for (const peer of this.ctx.getWebSockets()) {
      if (peer !== ws) {
        try {
          peer.send(broadcast);
        } catch (_) {}
      }
    }
  }

  async webSocketClose(ws: WebSocket): Promise<void> {
    const tags = this.ctx.getTags(ws);
    const role = tags[0] || "peer";
    structuredLog("info", "ws_disconnected", {
      roomKey: this.roomState?.roomKey || "unknown",
      role,
    });
    const notice = JSON.stringify({ type: "peer_disconnected", role, ts: Date.now() });
    for (const peer of this.ctx.getWebSockets()) {
      if (peer !== ws) {
        try {
          peer.send(notice);
        } catch (_) {}
      }
    }
  }

  async webSocketError(ws: WebSocket, err: unknown): Promise<void> {
    structuredLog("warn", "ws_error", {
      roomKey: this.roomState?.roomKey || "unknown",
      error: String(err),
    });
    await this.webSocketClose(ws);
  }

  async alarm(): Promise<void> {
    if (this.ctx.getWebSockets().length === 0) {
      if (this.roomState?.roomKey) {
        const lobby = this.env.LOBBY_DIRECTORY.getByName("global-lobby");
        await lobby.removeRoom(this.roomState.roomKey);
      }
      await this.ctx.storage.deleteAll();
      this.roomState = null;
    } else {
      await this.ctx.storage.setAlarm(Date.now() + ROOM_TTL_MS);
    }
  }
}

async function generateIceServers(env: Env): Promise<{ iceServers: Array<Record<string, unknown>>; hasTurn: boolean }> {
  const defaultStun: Array<Record<string, unknown>> = [
    { urls: "stun:stun.cloudflare.com:3478" },
    { urls: "stun:stun.l.google.com:19302" },
    { urls: "stun:stun1.l.google.com:19302" },
  ];
  if (!env.TURN_KEY_ID || !env.TURN_KEY_API_TOKEN) {
    return { iceServers: defaultStun, hasTurn: false };
  }

  try {
    const resp = await fetch(
      `https://rtc.live.cloudflare.com/v1/turn/keys/${encodeURIComponent(env.TURN_KEY_ID)}/credentials/generate-ice-servers`,
      {
        method: "POST",
        headers: {
          Authorization: `Bearer ${env.TURN_KEY_API_TOKEN}`,
          "Content-Type": "application/json",
        },
        body: JSON.stringify({ ttl: 3600 }),
      }
    );
    if (!resp.ok) {
      structuredLog("warn", "turn_api_failed", { status: resp.status });
      return { iceServers: defaultStun, hasTurn: false };
    }
    const payload = (await resp.json()) as { iceServers?: Array<Record<string, unknown>> };
    const cfServers = Array.isArray(payload.iceServers) ? payload.iceServers : [];
    return {
      iceServers: [...defaultStun, ...cfServers],
      hasTurn: cfServers.length > 0,
    };
  } catch (err) {
    structuredLog("error", "turn_api_exception", { error: String(err) });
    return { iceServers: defaultStun, hasTurn: false };
  }
}

export default {
  async fetch(request: Request, env: Env): Promise<Response> {
    const origin = request.headers.get("Origin");
    if (request.method === "OPTIONS") {
      return new Response(null, { status: 204, headers: corsHeaders(origin) });
    }

    const url = new URL(request.url);
    const path = url.pathname;

    if (path === "/" || path === "/health") {
      return jsonResponse(
        {
          ok: true,
          service: "league-soccer-signaling",
          version: "0.7.0",
          turnConfigured: Boolean(env.TURN_KEY_ID && env.TURN_KEY_API_TOKEN),
        },
        200,
        origin
      );
    }

    if (path === "/api/ice-servers" && (request.method === "GET" || request.method === "POST")) {
      const ice = await generateIceServers(env);
      return jsonResponse(ice, 200, origin);
    }

    const lobby = env.LOBBY_DIRECTORY.getByName("global-lobby");

    if (path === "/api/rooms" && request.method === "GET") {
      const rooms = await lobby.listRooms();
      return jsonResponse({ rooms }, 200, origin);
    }

    if (path === "/api/rooms" && request.method === "POST") {
      let body: Record<string, unknown> = {};
      try {
        body = (await request.json()) as Record<string, unknown>;
      } catch (_) {
        return jsonResponse({ error: "Invalid JSON body" }, 400, origin);
      }
      const roomKey =
        typeof body.roomKey === "string" && /^LS-[A-Z0-9]{4,8}$/.test(body.roomKey)
          ? body.roomKey
          : generateRoomKey();
      const now = Date.now();
      const roomName = typeof body.roomName === "string" && body.roomName.trim() ? body.roomName.trim() : "Online Match";
      const hostName = typeof body.hostName === "string" && body.hostName.trim() ? body.hostName.trim() : "Player 1";
      const version = typeof body.version === "string" ? body.version : "0.7.0";
      const hasPassword = Boolean(body.hasPassword);

      const roomStub = env.MATCH_ROOM.getByName(roomKey);
      const state: StoredRoomState = {
        roomKey,
        roomName,
        hostName,
        guestName: "",
        version,
        status: "waiting",
        hostTeamId: typeof body.hostTeamId === "number" ? body.hostTeamId : 201,
        guestTeamId: typeof body.guestTeamId === "number" ? body.guestTeamId : 202,
        hostSdpOffer: typeof body.hostSdpOffer === "string" ? body.hostSdpOffer : "",
        guestSdpAnswer: "",
        updatedAtMs: now,
      };
      await roomStub.initializeRoom(state);
      await lobby.upsertRoom({
        roomKey,
        roomName,
        hostName,
        hasPassword,
        version,
        playerCount: 1,
        status: "waiting",
        updatedAtMs: now,
      });

      structuredLog("info", "room_created", { roomKey, roomName, hostName });
      return jsonResponse({ ok: true, roomKey, state }, 201, origin);
    }

    const wsMatch = path.match(/^\/ws\/room\/([A-Za-z0-9_-]{3,24})$/);
    if (wsMatch) {
      const roomKey = wsMatch[1].toUpperCase();
      const roomStub = env.MATCH_ROOM.getByName(roomKey);
      return roomStub.fetch(request);
    }

    const roomDelete = path.match(/^\/api\/rooms\/([A-Za-z0-9_-]{3,24})$/);
    if (roomDelete && request.method === "DELETE") {
      const roomKey = roomDelete[1].toUpperCase();
      await lobby.removeRoom(roomKey);
      return jsonResponse({ ok: true, roomKey }, 200, origin);
    }

    return jsonResponse({ error: "Not found" }, 404, origin);
  },
};
