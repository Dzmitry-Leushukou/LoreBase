# LoreBase

**English** · [Русский](README.ru.md)

A bilingual (ru/en) wiki with pre-moderation. Anyone can read. Every article edit goes into a queue and becomes visible only after a moderator approves it. The backend is six C++20 services (Drogon); the frontend is React.

## Architecture

```
Browser ──► frontend (nginx, :3000) ──► gateway (:8080) ──► user-service
                                                        ├─► article-service
                                                        ├─► comment-service
                                                        ├─► report-service
                                                        └─► notification-service
```

Services talk over HTTP through the gateway and exchange events through RabbitMQ (`lore.events`). Events are written to `event_outbox` and delivered to consumers with deduplication through `event_receipts`.

| Service | Responsibility |
|---|---|
| `gateway` | The only public entry point. Checks the JWT, permissions and minimum role against the route table (`gateway/policy.cpp`), applies rate limiting (Redis), CORS and body size limits. Serves the SSE notification stream |
| `user-service` | Registration, login, refresh and logout, profile and avatar, roles, bans, audit log |
| `article-service` | Article tree, translations and version history, diff, search, edit proposals, moderation queue, images |
| `comment-service` | Threaded comments on translations |
| `report-service` | Reports and their review by moderators |
| `notification-service` | Notifications, stored in the database and delivered over SSE with replay of missed events |

Storage: PostgreSQL (each service has its own schema and database role), Redis, MinIO for images and avatars. Schemas live in `infra/postgres/*.sql` and are applied once, when the Postgres volume is created.

Database access is plain SQL only: every query is written by hand and sent with `execSqlSync` and positional parameters (`$1`, `$2`, ...). There is no ORM, no mappers and no generated models. Node moves and deletion run as stored procedures in the schema files.

### Roles

`user` → `moderator` → `admin` → `superadmin`. Permissions are granted to roles through `role_permissions`. For example `content.moderate`, `reports.moderate` and `users.ban` start at moderator, and `roles.manage` starts at admin. The owner account is created from `SUPERADMIN_LOGIN` and `SUPERADMIN_PASSWORD`.

### Content model

A node (`nodes`) is an element of the tree. Each node has translations (`translations`), one per language, and each translation has versions (`versions`). A section's background image is inherited by nested articles. Edits, moves and deletions of nodes go through proposals (`edit_proposals`); moves and deletions are performed by stored procedures.

## Running

Requires Docker with Compose and Python 3.

```powershell
copy .env.example .env
```

Replace every `replace-with-a-strong-secret` in `.env` with your own value, then:

```powershell
.\demo.ps1
```

The script builds the images, starts the stack and fills the wiki with demo data. The UI is at [http://localhost:3000](http://localhost:3000) and the API at `http://localhost:8080`.

Without demo data: `docker compose up -d --build --wait`.

### Demo data

`scripts/seed.py` fills the wiki through the public API, so every change goes through proposals and moderation, and produces history, notifications and audit entries. Re-running it adds only what is missing and never wipes the database. If the stack is already up, run it directly: `python scripts/seed.py --heroes5 --showcase --folklore`.

| Login | Role | Password |
|---|---|---|
| `anna_lebedeva` | user | `DEMO_PASSWORD` |
| `mark_holloway` | moderator | `DEMO_PASSWORD` |
| `elena_voss` | admin | `DEMO_PASSWORD` |
| `nina_brandt`, `pavel_orlov`, `liam_reyes`, `sofia_marin`, `james_whitlock`, `darya_volkova`, `irina_belova`, `tom_ashford` | user, demo authors | `DEMO_PASSWORD` |
| `gold_seller_77` | banned user | sign-in is refused |
| `SUPERADMIN_LOGIN` | superadmin | `SUPERADMIN_PASSWORD` |

Flags: `--users-only` creates only the accounts, `--published-only` skips the pending proposal and report (used by the API tests), `--heroes5` adds the Heroes V section with images in English and Russian, `--folklore` adds the bilingual Slavic Folk Tales universe illustrated with public-domain paintings by Vasnetsov, Bilibin, Repin and others (sources in `scripts/demo/folklore/CREDITS.md`), `--showcase` adds the extended demo: The Witcher branch and the original Ashen Archipelago world with illustrations and section backgrounds, version history, a move, an approved deletion, rejected and outdated proposals, avatars, threaded discussions with an edited and a deleted comment, resolved and open reports, and pending proposals in the moderation queue. The texts and pictures live in `scripts/demo/`. `LORE_API_URL` points the script at another API address.

The moderation queue hands out only the next item, so a first seed needs an empty queue. The edit limit (20 per day per author by default) still applies.

## Tests

```powershell
.\test.ps1
```

The script starts the stack, checks the health of every service, runs the C++ tests inside the containers (`event_tests`, `user_tests`, `article_tests`) and the API tests `tests/test_*_api.py`. Frontend tests:

```powershell
cd frontend
npm ci
npm test
```

## Layout

```
gateway/ user-service/ article-service/
comment-service/ report-service/ notification-service/   services
shared/                  common library: DB, events, Redis, MinIO, JWT, HTTP
frontend/src/            React 19 + Vite, locales in locales/{ru,en}.json
infra/                   SQL schemas, Postgres and MinIO initialization
scripts/                 demo data seeding
tests/                   C++ and Python API tests
```

## Configuration

Everything is set in `.env`; the template is `.env.example`. Main settings: ports (`GATEWAY_PORT`, `FRONTEND_PORT`, `MINIO_PORT`), per-service database passwords and storage keys, `JWT_SECRET`, `SUPERADMIN_*`, `RATE_LIMIT_REQUESTS` and `RATE_LIMIT_WINDOW_SECONDS`, `AUDIT_RETENTION_DAYS`, `AVATAR_MAX_BYTES`.
