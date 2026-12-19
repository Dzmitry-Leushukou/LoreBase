# LoreBase

[English](README.md) · **Русский**

Двуязычная (ru/en) вики с премодерацией. Читать могут все, а любая правка статьи сначала попадает в очередь и становится видна после одобрения модератором. Бэкенд — шесть сервисов на C++20 (Drogon), фронтенд — React.

## Как это устроено

```
Браузер ──► frontend (nginx, :3000) ──► gateway (:8080) ──► user-service
                                                        ├─► article-service
                                                        ├─► comment-service
                                                        ├─► report-service
                                                        └─► notification-service
```

Сервисы общаются по HTTP через gateway и обмениваются событиями через RabbitMQ (`lore.events`). События пишутся в `event_outbox` и доставляются потребителям с дедупликацией через `event_receipts`.

| Сервис | Отвечает за |
|---|---|
| `gateway` | Единственная публичная точка входа. Проверяет JWT, права и минимальную роль по таблице маршрутов (`gateway/policy.cpp`), ограничивает частоту запросов (Redis), CORS, лимит тела. Отдаёт SSE-поток уведомлений |
| `user-service` | Регистрация, вход, refresh и выход, профиль и аватар, роли, баны, журнал аудита |
| `article-service` | Дерево статей, переводы и история версий, diff, поиск, предложения правок, очередь модерации, изображения |
| `comment-service` | Древовидные комментарии к переводам |
| `report-service` | Жалобы и их разбор модераторами |
| `notification-service` | Уведомления, хранятся в БД, доставляются по SSE с повтором пропущенного |

Хранилища: PostgreSQL (у каждого сервиса своя схема и своя роль БД), Redis, MinIO для изображений и аватаров. Схемы лежат в `infra/postgres/*.sql` и применяются один раз при создании тома Postgres.

К базе ходим только чистым SQL: каждый запрос написан руками и отправляется через `execSqlSync` с позиционными параметрами (`$1`, `$2`, ...). Никакой ORM, мапперов и сгенерированных моделей нет. Перенос и удаление узлов сделаны хранимыми процедурами в файлах схем.

### Роли

`user` → `moderator` → `admin` → `superadmin`. Права выдаются ролям таблицей `role_permissions`: например `content.moderate`, `reports.moderate` и `users.ban` — с роли moderator, `roles.manage` — с admin. Владелец создаётся из `SUPERADMIN_LOGIN` и `SUPERADMIN_PASSWORD`.

### Модель контента

Узел (`nodes`) — элемент дерева. У узла есть переводы (`translations`) на каждый язык, у перевода — версии (`versions`). Фоновое изображение раздела наследуется вложенными статьями. Правка, перенос и удаление узла оформляются предложением (`edit_proposals`), а перенос и удаление выполняют хранимые процедуры.

## Запуск

Нужны Docker с Compose и Python 3.

```powershell
copy .env.example .env
```

Замените в `.env` все `replace-with-a-strong-secret` на свои значения, затем:

```powershell
.\demo.ps1
```

Скрипт собирает образы, поднимает стек и наполняет вики демо-данными. Интерфейс откроется на [http://localhost:3000](http://localhost:3000), API — на `http://localhost:8080`.

Без демо-данных: `docker compose up -d --build --wait`.

### Демо-данные

`scripts/seed.py` наполняет вики через публичный API, поэтому все изменения проходят через предложения и модерацию, а заодно появляются история, уведомления и записи аудита. Повторный запуск добавляет только недостающее и базу не очищает. Если стек уже поднят, можно запустить напрямую: `python scripts/seed.py --heroes5 --showcase --folklore`.

| Логин | Роль | Пароль |
|---|---|---|
| `anna_lebedeva` | пользователь | `DEMO_PASSWORD` |
| `mark_holloway` | модератор | `DEMO_PASSWORD` |
| `elena_voss` | администратор | `DEMO_PASSWORD` |
| `nina_brandt`, `pavel_orlov`, `liam_reyes`, `sofia_marin`, `james_whitlock`, `darya_volkova`, `irina_belova`, `tom_ashford` | пользователи, авторы демо | `DEMO_PASSWORD` |
| `gold_seller_77` | заблокирован | вход запрещён |
| `SUPERADMIN_LOGIN` | владелец | `SUPERADMIN_PASSWORD` |

Флаги: `--users-only` создаёт только аккаунты, `--published-only` не создаёт ожидающую правку и жалобу (так его используют API-тесты), `--heroes5` добавляет раздел Heroes V с картинками на английском и русском, `--folklore` — двуязычную вселенную «Славянские сказания» с картинами Васнецова, Билибина, Репина и других художников из общественного достояния (источники в `scripts/demo/folklore/CREDITS.md`), `--showcase` — расширенное демо: ветку «Ведьмака» и авторский мир «Пепельный архипелаг» с иллюстрациями и фонами разделов, историю версий, перенос, одобренное удаление, отклонённую и устаревшую правки, аватары, ветки обсуждений с отредактированным и удалённым комментарием, рассмотренные и открытые жалобы, ожидающие правки в очереди модерации. Тексты и картинки лежат в `scripts/demo/`. `LORE_API_URL` задаёт другой адрес API.

Очередь модерации выдаёт только следующую карточку, поэтому для первого наполнения она должна быть пустой. Лимит правок (по умолчанию 20 в сутки на автора) продолжает действовать.

## Тесты

```powershell
.\test.ps1
```

Скрипт поднимает стек, проверяет health всех сервисов, запускает C++-тесты внутри контейнеров (`event_tests`, `user_tests`, `article_tests`) и API-тесты `tests/test_*_api.py`. Тесты фронтенда:

```powershell
cd frontend
npm ci
npm test
```

## Структура

```
gateway/ user-service/ article-service/
comment-service/ report-service/ notification-service/   сервисы
shared/                  общая библиотека: БД, события, Redis, MinIO, JWT, HTTP
frontend/src/            React 19 + Vite, локали в locales/{ru,en}.json
infra/                   SQL-схемы, инициализация Postgres и MinIO
scripts/                 наполнение демо-данными
tests/                   C++ и Python API-тесты
```

## Конфигурация

Всё задаётся в `.env`, шаблон — `.env.example`. Основное: порты (`GATEWAY_PORT`, `FRONTEND_PORT`, `MINIO_PORT`), пароли БД и ключи хранилища по сервисам, `JWT_SECRET`, `SUPERADMIN_*`, `RATE_LIMIT_REQUESTS` и `RATE_LIMIT_WINDOW_SECONDS`, `AUDIT_RETENTION_DAYS`, `AVATAR_MAX_BYTES`.
