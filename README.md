# LoreBase

**English** · [Русский](README.ru.md)

A wiki for fictional worlds, in English and Russian. Anyone can read it. Every change (a new article, an edit, a translation, a move or a deletion) waits in a queue until a moderator approves it.

Backend: six C++20 services on Drogon, PostgreSQL, Redis, RabbitMQ and MinIO. Frontend: React 19.

![Home page](docs/screenshots/home.png)

## Screenshots

<table>
  <tr>
    <td width="50%"><img src="docs/screenshots/article.png" alt="Article"></td>
    <td width="50%"><img src="docs/screenshots/discussion.png" alt="Discussion"></td>
  </tr>
  <tr>
    <td><b>Article.</b> Universes are trees of articles. A section background carries over to the pages inside it.</td>
    <td><b>Discussion.</b> Threaded comments. Authors can edit and delete their own comments, and moderators can delete any.</td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/history.png" alt="Version history"></td>
    <td><img src="docs/screenshots/editor.png" alt="Editor"></td>
  </tr>
  <tr>
    <td><b>History.</b> Every published version is kept. Pick any two to compare them line by line.</td>
    <td><b>Editor.</b> Markdown with a live preview. You can attach images and set one as the section background.</td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/moderation.png" alt="Moderation"></td>
    <td><img src="docs/screenshots/search.png" alt="Search"></td>
  </tr>
  <tr>
    <td><b>Moderation.</b> Proposals and reports come in the order they were sent. Taking one reserves it for 30 minutes so two moderators never review the same item. A moderator who reloads the page gets the same item back.</td>
    <td><b>Search.</b> Full-text search in both languages. You can narrow it to one branch of the tree.</td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/users.png" alt="User management"></td>
    <td><img src="docs/screenshots/audit.png" alt="Activity log"></td>
  </tr>
  <tr>
    <td><b>Users.</b> Admins change roles, and moderators ban and unban users. A ban ends all of that user's sessions at once.</td>
    <td><b>Activity log.</b> Sign-ins, decisions, role changes and bans, filtered by what your role is allowed to see.</td>
  </tr>
</table>

Notifications arrive over SSE, so pages update without a reload.

## Quick start

You need Docker with Compose and Python 3.

```powershell
copy .env.example .env
```

Replace every `replace-with-a-strong-secret` in `.env`, then run:

```powershell
.\demo.ps1
```

The script builds the images, starts the stack and fills the wiki with demo content. The site is at [http://localhost:3000](http://localhost:3000) and the API at `http://localhost:8080`.

To start without demo content, run `docker compose up -d --build --wait`.

## Demo content

| Login | Role | Password |
|---|---|---|
| `anna_lebedeva` | user | `DEMO_PASSWORD` |
| `mark_holloway` | moderator | `DEMO_PASSWORD` |
| `elena_voss` | admin | `DEMO_PASSWORD` |
| `nina_brandt`, `pavel_orlov`, `liam_reyes`, `sofia_marin`, `james_whitlock`, `darya_volkova`, `irina_belova`, `tom_ashford` | user, article authors | `DEMO_PASSWORD` |
| `gold_seller_77` | banned | sign-in is refused |
| `SUPERADMIN_LOGIN` | superadmin | `SUPERADMIN_PASSWORD` |

`scripts/seed.py` writes the content through the public API. Every article goes through a proposal and an approval, so the demo also has history, notifications and audit entries. Running the script again adds only what is missing and never clears the database. If the stack is already running, call it directly with `python scripts/seed.py --heroes5 --showcase --folklore`.

| Flag | Adds |
|---|---|
| `--heroes5` | Heroes of Might and Magic V: 14 articles on the factions, the world of Ashan and combat |
| `--showcase` | The Witcher and the original Ashen Archipelago world, plus version history, a move, an approved deletion, rejected and outdated proposals, avatars, comment threads, reports, and items waiting in the moderation queue |
| `--folklore` | Slavic Folk Tales: 16 articles illustrated with paintings by Vasnetsov, Bilibin, Repin, Shishkin, Kramskoi and Kuindzhi |
| `--users-only` | Accounts only |
| `--published-only` | No pending proposal or report (the API tests use this) |

All articles exist in both languages. Texts and images live in `scripts/demo/`: one Markdown file per article and language (`<slug>.en.md`, `<slug>.ru.md`) with an `assets/` folder next to them. Edit a file and run the seed again, and the article gets a new version through the usual proposal and approval. `LORE_API_URL` points the script at a different API.

The Ashen Archipelago illustrations and the avatars were drawn for this project. The Slavic Folk Tales paintings are public domain from Wikimedia Commons, with sources listed in `scripts/demo/folklore/CREDITS.md`.

The seed approves its own proposals as `mark_holloway`. If other items are already waiting in the queue, the seed skips them, and they stay reserved for `mark_holloway` until the lease runs out (`MODERATION_LEASE_SECONDS`, 30 minutes by default).

## Architecture

```
Browser ──► frontend (nginx, :3000) ──► gateway (:8080) ──► user-service
                                                        ├─► article-service
                                                        ├─► comment-service
                                                        ├─► report-service
                                                        └─► notification-service
```

| Service | Responsibility |
|---|---|
| `gateway` | The only public entry point. Checks the JWT, the permission and the minimum role for each route (`gateway/policy.cpp`). Applies rate limits (Redis), CORS and body size limits. Serves the SSE notification stream |
| `user-service` | Registration, sign-in, token refresh, profile and avatar, roles, bans, activity log |
| `article-service` | Article tree, translations, versions, diff, search, proposals, moderation queue, images |
| `comment-service` | Threaded comments on translations |
| `report-service` | Reports and their review |
| `notification-service` | Notifications, stored in the database and pushed over SSE, with replay of missed events |

Services call each other over HTTP and exchange events through RabbitMQ (`lore.events`). Each service first writes an event to its `event_outbox` table. The event is delivered after that, and `event_receipts` drops duplicates on the receiving side.

Each service has its own PostgreSQL database and role. The schemas are in `infra/postgres/*.sql` and are applied once, when the Postgres volume is created. All queries are plain SQL written by hand and run with `execSqlSync` and positional parameters (`$1`, `$2`, …), with no ORM and no generated models. Moving and deleting nodes are stored procedures. Images and avatars are stored in MinIO.

Roles go `user` → `moderator` → `admin` → `superadmin`, and permissions are attached to roles in `role_permissions`. Moderators get `content.moderate`, `reports.moderate` and `users.ban`, and admins also get `roles.manage`. The superadmin account is created from `SUPERADMIN_LOGIN` and `SUPERADMIN_PASSWORD`.

A node (`nodes`) is one place in the tree. It has one translation per language (`translations`), and each translation has its versions (`versions`). Edits, moves and deletions all go through `edit_proposals`.

## Tests

```powershell
.\test.ps1
```

The script starts the stack and checks that every service is healthy. It then runs the C++ tests inside the containers (`event_tests`, `user_tests`, `article_tests`) and the API tests in `tests/test_*_api.py`.

The API tests write to the same databases as the running stack and expect an empty moderation queue. Run them on a fresh stack (`docker compose down -v` first), and run `.\demo.ps1` again afterwards if you want the demo back.

Frontend:

```powershell
cd frontend
npm ci
npm test
```

## Repository layout

```
gateway/ user-service/ article-service/
comment-service/ report-service/ notification-service/   services
shared/                  common code: database, events, Redis, MinIO, JWT, HTTP
frontend/src/            React 19 + Vite; texts in locales/{ru,en}.json
infra/                   SQL schemas, Postgres and MinIO setup
scripts/                 demo content and seeding
tests/                   C++ and Python API tests
docs/screenshots/        images for this README
```

## Configuration

Everything is set in `.env`; `.env.example` is the template. Main settings:
- ports: `GATEWAY_PORT`, `FRONTEND_PORT`, `MINIO_PORT`;
- database passwords and storage keys for each service;
- `JWT_SECRET` and `SUPERADMIN_*`;
- limits and retention: `RATE_LIMIT_REQUESTS`, `RATE_LIMIT_WINDOW_SECONDS`, `AUDIT_RETENTION_DAYS`, `AVATAR_MAX_BYTES`.
