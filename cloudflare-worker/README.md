# League-Soccer Cloudflare Worker (WebSocket Signaling & TURN)

Düşük gecikmeli **WebSocket room signaling** + **Durable Objects (Hibernation + SQLite)** + opsiyonel **Cloudflare Realtime TURN** (4G/5G CGNAT mobil veri bağlantıları için) sağlayan Worker sunucusu.

## Uç Noktalar / Endpoints
- `GET /health` — Worker durumu ve TURN aktiflik kontrolü
- `GET /api/rooms` / `POST /api/rooms` — Oda listesi & `LS-XXXXXX` oda açma (`LobbyDirectory` Durable Object)
- `GET /ws/room/:roomKey?role=host|guest` — Oda içi gerçek zamanlı SDP Offer/Answer/ICE ve durum senkronizasyonu (`MatchRoom` Durable Object WebSocket Hibernation)
- `POST /api/ice-servers` — STUN + (ayarlıysa) tek kullanımlık Cloudflare TURN ICE kimlik bilgileri

## Kurulum ve Yayınlama / Setup & Deploy

```bash
cd cloudflare-worker
npm install

# İsteğe bağlı: 4G/5G simetrik NAT (CGNAT) için Cloudflare TURN sırları
npx wrangler secret put TURN_KEY_ID
npx wrangler secret put TURN_KEY_API_TOKEN

# Yerel test
npx wrangler dev

# Üretime deploy (*.workers.dev)
npx wrangler deploy
```

Deploy sonrasında oluşan URL'yi `data/online_config.json` (veya GitHub Actions Secret olarak `SIGNALING_WORKER_URL`) içine ekleyin:

```json
{
  "signaling_worker_url": "https://league-soccer-signaling.<hesabiniz>.workers.dev"
}
```
