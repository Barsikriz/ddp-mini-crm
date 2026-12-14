# DDP Mini CRM

A small CRM prototype for tracking sales leads, managing their lifecycle and calculating sales funnel metrics. Developed as a university team project (Case 3 — Mini CRM).

The backend is written in C17. PostgreSQL is the single source of truth, a React application provides the Kanban interface, and a local 1C:Enterprise configuration acts as a reporting mirror. Only synthetic data is used.

## Features

- Lead creation, editing, listing and filtering.
- Kanban board with validated stage transitions and rollback reasons.
- Atomic updates and an auditable stage history.
- Sales funnel, stage conversion, average stage duration and conversion by source.
- Transactional CSV import with validation and duplicate detection.
- CSV and JSON report exports.
- CSV snapshot exchange with 1C:Enterprise, including repeatable imports and a funnel report.
- Automated acceptance tests with independently calculated reference metrics.

## Architecture

```text
 React / TypeScript / Vite
           |
       HTTP / JSON
           |
 C17 backend (CivetWeb, cJSON)
           |
     DAL / libpq
           |
      PostgreSQL
           |
    CSV snapshot (via API)
           |
  1C:Enterprise 8.3
  Lead directory, history register, funnel report
```

The frontend does not connect directly to PostgreSQL. SQL queries are implemented in the data access layer (DAL). The 1C configuration receives snapshots from the backend and does not write changes back to PostgreSQL.

## Technology stack

| Component | Technology |
| --- | --- |
| Backend | C17, CivetWeb, cJSON, libpq |
| Database | PostgreSQL 18 (tested with 18.6) |
| Frontend | React, TypeScript, Vite, Tailwind CSS, Axios |
| Reporting mirror | 1C:Enterprise 8.3 (8.3.27.2342) |
| Build | GNU Make, GCC, pkg-config |
| Acceptance tests | Python 3, standard library only |
| Development environment | Linux / WSL2, Windows |

## Repository layout

```text
backend/
  include/                 Public C headers
  src/
    main.c                 Server lifecycle
    router.c               HTTP handlers and serialization
    db.c                   PostgreSQL connection
    kanban_repo.c          Lead operations and stage transitions
    analytics_repo.c       Reports and exports
    import_repo.c          CSV import and validation
  tests/                   Backend development tests
  public/                  Static document root
db/                       SQL migrations and seed data
frontend/                 React application
data/C03/                 Generated T1/T2 fixtures and golden results
acceptance.py             Fixture generator and HTTP acceptance tests
Makefile                  Native backend build
.env.example              Database configuration template
```

The 1C database (`DDP_CRM.dt`) and configuration (`DDP_CRM.cf`) are distribution artifacts provided separately or alongside the repository.

## Quick start

### 1. Install dependencies

Run the backend in Linux or WSL2. PostgreSQL must support `COPY ... HEADER MATCH` and the built-in SHA-256 function; PostgreSQL 18 is the tested version.

```bash
sudo apt update
sudo apt install build-essential pkg-config postgresql postgresql-contrib \
    libpq-dev libcivetweb-dev libcjson-dev curl python3
sudo service postgresql start
```

For the frontend, install a supported Node.js version compatible with its lockfile (Node.js 22.12+ recommended).

### 2. Configure PostgreSQL

For a new installation only, create the application role and database:

```bash
sudo -u postgres createuser --pwprompt ddp_app
sudo -u postgres createdb -O ddp_app ddp_crm
```

Create `.env` from `.env.example`, or use the following template. Replace the placeholder password with the password set above.

```dotenv
DB_HOST=127.0.0.1
DB_PORT=5432
DB_NAME=ddp_crm
DB_USER=ddp_app
DB_PASSWORD='replace-with-your-password'
```

Keep `.env` out of version control. The commands below assume Bash and are run from the project root.

```bash
set -a
source .env
set +a
```

Apply the migrations in order, once per new database:

```bash
export PGPASSWORD="$DB_PASSWORD"
psql -h "$DB_HOST" -p "$DB_PORT" -U "$DB_USER" -d "$DB_NAME" \
    -v ON_ERROR_STOP=1 -f db/migrations/001_init.sql
psql -h "$DB_HOST" -p "$DB_PORT" -U "$DB_USER" -d "$DB_NAME" \
    -v ON_ERROR_STOP=1 -f db/migrations/002_frontend_compat.sql
psql -h "$DB_HOST" -p "$DB_PORT" -U "$DB_USER" -d "$DB_NAME" \
    -v ON_ERROR_STOP=1 -f db/migrations/003_final_acceptance.sql
```

Ensure the required dictionaries are populated. The following commands are safe if these keys already exist:

```bash
psql -h "$DB_HOST" -p "$DB_PORT" -U "$DB_USER" -d "$DB_NAME" \
    -v ON_ERROR_STOP=1 <<'SQL'
INSERT INTO sources(code, name) VALUES
    ('site', 'Website'), ('ads', 'Advertising'), ('call', 'Phone call')
ON CONFLICT DO NOTHING;
INSERT INTO statuses(code, name, position, is_terminal) VALUES
    ('new', 'New', 1, false),
    ('qualified', 'Qualified', 2, false),
    ('proposal', 'Proposal', 3, false),
    ('won', 'Won', 4, true),
    ('lost', 'Lost', 4, true)
ON CONFLICT DO NOTHING;
SQL
```

For a demonstration database, optionally load sample leads and managers:

```bash
psql -h "$DB_HOST" -p "$DB_PORT" -U "$DB_USER" -d "$DB_NAME" \
    -v ON_ERROR_STOP=1 -f db/seeds/002_frontend_demo.sql
unset PGPASSWORD
```

Do not load demo leads into the acceptance test database. If any migration fails, resolve the error before proceeding. Do not reapply migrations to an existing initialized database.

### 3. Build and run the backend

```bash
make server
./build/ddp-server
```

The HTTP server listens on `127.0.0.1:8080`. In another terminal:

```bash
curl -fsS http://127.0.0.1:8080/health
curl -fsS http://127.0.0.1:8080/api/leads
```

Expected health response: `{"status":"ok"}`. Stop the server with Ctrl+C.

### 4. Run the frontend

In a separate terminal, while the backend is running:

```bash
cd frontend
npm ci
npm run dev
```

Open <http://127.0.0.1:5173>. Vite proxies `/api` requests to the backend on port 8080. MSW mocks should remain disabled for integration testing. If a previously registered mock service worker intercepts requests, unregister it in browser developer tools and reload the page.

On WSL, use the Linux filesystem for the frontend working directory if npm encounters permission errors on a mounted Windows drive. The development server is the verified integration path; a production frontend build has not been validated as part of the backend acceptance tests.

## REST API

Base URL: `http://127.0.0.1:8080`

| Method | Path | Purpose |
| --- | --- | --- |
| GET | `/health` | Server health |
| GET | `/api/leads` | List leads |
| GET | `/api/leads/{id}` | Read a single lead (404 if absent) |
| POST | `/api/leads` | Create a lead |
| PUT | `/api/leads/{id}` | Replace editable lead fields |
| PATCH | `/api/leads/{id}/stage` | Change the lead stage |
| GET | `/api/sources` | Source dictionary |
| GET | `/api/managers` | Manager dictionary |
| GET | `/api/reports/funnel` | Funnel counts, conversion and duration |
| GET | `/api/reports/sources` | Conversion by source |
| GET | `/api/reports/export` | CSV report export |
| GET | `/api/reports/export?format=json` | JSON report export |
| POST | `/api/import` | CSV dataset import |
| GET | `/api/1c/snapshot` | Complete CSV snapshot for 1C |

The list and report endpoints support `source`, `manager`, `dateFrom` and `dateTo`. Dates use `YYYY-MM-DD` and filter the lead creation date in UTC. Manager filtering uses a case-sensitive substring of the current manager name. The snapshot endpoint does not accept these filters.

### Create and edit a lead

Use existing source and manager identifiers from the dictionary endpoints. Manager IDs are represented as strings in create/edit requests.

```bash
curl -i -X POST http://127.0.0.1:8080/api/leads \
    -H 'Content-Type: application/json' \
    -H 'X-User-Role: manager' \
    -d '{"name":"Demo Company","source":"site","owner_id":"1"}'
```

The response includes the current `owner_id` (string or null). Use `GET /api/leads/{id}` to read it back. Use the returned `lead_id` in a `PUT /api/leads/{id}` request with the same three fields to edit the card. Stage changes are not allowed through the card editing endpoint.

### Lead lifecycle

```text
new --> qualified --> proposal --> won
  ^         |  ^          |   \--> lost
  +---------+  +----------+
```

Only adjacent forward transitions are allowed. A manager can move a non-terminal lead back by one stage, provided a non-empty reason is supplied. `won` and `lost` are terminal states. Each transition closes the current interval, opens a new interval and records the actor and reason in one transaction.

```bash
# Replace 1 with the ID of an existing lead in the new stage.
curl -i -X PATCH http://127.0.0.1:8080/api/leads/1/stage \
    -H 'Content-Type: application/json' \
    -H 'X-User-Role: manager' \
    -d '{"stage":"qualified"}'

# Roll back from qualified to new.
curl -i -X PATCH http://127.0.0.1:8080/api/leads/1/stage \
    -H 'Content-Type: application/json' \
    -H 'X-User-Role: manager' \
    -d '{"stage":"new","reason":"Qualification needs review"}'
```

### Demo access control

The `X-User-Role` header simulates access control for the prototype:

- `manager`, `head` and `admin` can create/edit leads and make forward transitions.
- Only `manager` can perform a rollback.
- Only `admin` can import datasets.
- Read endpoints do not require authentication.

Typical responses include `200 OK`, `201 Created`, `400 Bad Request`, `403 Forbidden`, `404 Not Found`, `405 Method Not Allowed`, `409 Conflict`, `413 Payload Too Large`, `415 Unsupported Media Type` and `500 Internal Server Error`.

**Security notice:** the role header is client-controlled and is not real authentication. The server is intended for local demonstration, not public deployment.

## Analytics

The funnel report distinguishes current occupancy (`count`) from historical reach (`reached_count`). Repeated visits after rollback are counted only once per lead and stage.

- Stage conversion: unique leads reaching the stage / unique leads reaching its predecessor × 100. Both terminal stages use `proposal` as their predecessor.
- Overall source conversion: leads reaching `won` / total leads from the source × 100.
- Average duration: sum of completed intervals for each lead and stage, averaged over leads with at least one completed interval on that stage, expressed in hours.

Open intervals do not contribute to measured duration. Undefined ratios and missing duration observations are returned as JSON `null`; results are rounded to two decimal places. Source and owner attribution use current lead metadata.

```bash
curl -fsS 'http://127.0.0.1:8080/api/reports/funnel?source=site' \
    | python3 -m json.tool
curl -fsS http://127.0.0.1:8080/api/reports/sources \
    | python3 -m json.tool
```

## CSV import and export

### Import datasets

The importer accepts UTF-8 CSV in the Case 3 fixture format:

`leads.csv`:

```csv
lead_id,source,created_at,stage
10001,site,2026-12-01T10:00:00Z,qualified
```

`lead_stages.csv`:

```csv
lead_id,stage,ts
10001,new,2026-12-01T10:00:00Z
10001,qualified,2026-12-01T11:00:00Z
```

```bash
curl -fsS http://127.0.0.1:8080/api/import \
    -H 'X-User-Role: admin' \
    -F 'file=@leads.csv' \
    -F 'history=@lead_stages.csv'
```

The `history` part may be omitted only when every imported lead is in the `new` stage. Initial history is generated automatically in that case. `qual` is normalized to `qualified`. Imported leads receive generated names and no assigned manager.

Import uses PostgreSQL `COPY FROM STDIN` and temporary staging tables. Invalid datasets are rejected atomically; existing lead IDs cannot be overwritten. SHA-256 content fingerprints prevent repeat imports of identical files. Historical imports allow forward transitions only because the input format contains no rollback authorization or reason. The upload limit is 2 MiB.

A successful import returns `accepted_count`, `rejected_count` and `duplicate`. Rejected datasets retain HTTP 400/409 and a diagnostic `error` string. After rollback, rejected attempts are logged in `import_log` with `status` and `error_message`; the count of rejected rows is not inferred for an atomically rejected dataset. Existing lead IDs are never overwritten. The current frontend upload helper supports one file; the full two-file workflow is available through the API and command line.

### Export reports

```bash
curl -fsS http://127.0.0.1:8080/api/reports/export -o funnel_report.csv
curl -fsS 'http://127.0.0.1:8080/api/reports/export?format=json' -o funnel_report.json
```

The report schema is `lead_id,stage,duration,source`. Each row represents a history interval. Duration is expressed in seconds, with empty CSV values or JSON `null` for open intervals.

## 1C:Enterprise integration

The local 1C configuration contains a lead directory (`Лиды`), an independent information register (`ИсторияСтадий`), a snapshot import processing form (`ЗагрузкаСнимка`) and a Data Composition System funnel report (`Воронка`).

1. Install 1C:Enterprise 8.3 with Configurator and create a local file-based information base. A suitable license or educational edition is required.
2. Restore `DDP_CRM.dt` via Configurator → Administration → Restore information base, or load `DDP_CRM.cf` into an empty configuration and update the database configuration.
3. Download a fresh snapshot in Windows PowerShell:

   ```powershell
   New-Item -ItemType Directory -Force C:\CRM | Out-Null
   curl.exe -fsS http://127.0.0.1:8080/api/1c/snapshot -o C:\CRM\snapshot_1c.csv
   ```

4. Open 1C:Enterprise, launch the snapshot import form, enter `C:\CRM\snapshot_1c.csv` and click **Загрузить CSV**.
5. Open **Воронка продаж** and click **Сформировать**.
6. Compare the report with `/api/reports/funnel` using the same snapshot data.

The snapshot response includes `X-Snapshot-Generated-At` (UTC export time); the CSV schema is unchanged. The snapshot includes lead attributes, unique history IDs, UTC timestamps, actors and reasons. Re-importing updates existing directory entries and register records by their PostgreSQL IDs rather than duplicating them. Missing records are not deleted automatically. The 1C mirror is not an authoritative data store and the exchange is one-way.

If the backend runs on a separate machine, an SSH tunnel can expose the remote loopback endpoint to the local Windows client:

```powershell
ssh -N -L 8080:127.0.0.1:8080 user@backend-host
```

Keep the tunnel open while downloading the snapshot. The SSH endpoint must be able to reach the remote backend. For a backend in WSL on the same PC, first try Windows localhost forwarding directly.

## Acceptance tests

`acceptance.py` requires only Python 3. It generates deterministic synthetic datasets and golden results independently of SQL.

```bash
python3 acceptance.py
```

Generated files are stored under `data/C03/T1/` and `data/C03/T2/`, with reference results under `data/C03/T1/golden/`.

### Run against an isolated database

Stop the demo backend before switching databases. Use a fresh test database with the same migrations and dictionaries but no leads. One way to prepare it from an initialized demo database is:

```bash
set -a
source .env
set +a
sudo -u postgres createdb -O ddp_app ddp_crm_test
export PGPASSWORD="$DB_PASSWORD"
set -o pipefail

pg_dump -h "$DB_HOST" -p "$DB_PORT" -U "$DB_USER" \
    --schema-only --no-owner --no-privileges ddp_crm \
    | psql -h "$DB_HOST" -p "$DB_PORT" -U "$DB_USER" \
        -v ON_ERROR_STOP=1 -d ddp_crm_test

pg_dump -h "$DB_HOST" -p "$DB_PORT" -U "$DB_USER" \
    --data-only -t public.sources -t public.managers -t public.statuses ddp_crm \
    | psql -h "$DB_HOST" -p "$DB_PORT" -U "$DB_USER" \
        -v ON_ERROR_STOP=1 -d ddp_crm_test

unset PGPASSWORD
DB_NAME=ddp_crm_test ./build/ddp-server
```

In another terminal, from the project root:

```bash
python3 acceptance.py --run
```

The test runner requires an empty lead database and modifies it. Recreate the isolated test database before each full run; do not run it against a database containing demonstration data. Use `--url` to select a different HTTP base URL.

### Recorded test results

The full acceptance suite passed on the development installation.

| Check | Result |
| --- | --- |
| T1: 200 leads, 560 history intervals | PASS |
| Repeat import / duplicate detection | PASS |
| Golden funnel, duration and source metrics | PASS |
| Source/date filters and invalid date rejection | PASS |
| CSV, JSON and 1C snapshot exports | PASS |
| T2: skipped stage, unknown source, invalid date, missing history, unknown stage, early history, ID conflict | PASS |
| Access rejection and preservation of data after invalid imports | PASS |
| FSM, rollback audit and interval continuity | PASS |

```text
ALL ACCEPTANCE CHECKS PASSED
```

T1 reference funnel:

| Stage | Current | Reached | Conversion from predecessor |
| --- | ---: | ---: | ---: |
| new | 40 | 200 | 100% |
| qualified | 40 | 160 | 80% |
| proposal | 40 | 120 | 75% |
| won | 60 | 60 | 50% |
| lost | 20 | 20 | 16.67% |

The 1C import and funnel report were also checked manually on a demonstration snapshot of 14 leads and 32 history records. The report matched the backend and repeated import did not change the report values. The automated HTTP suite does not execute the 1C client or test the browser UI.

## Development benchmark

A preliminary local WSL benchmark on 10 leads and 24 history records produced the following results:

| Metric | Observed value |
| --- | ---: |
| Native server executable | ~39 KiB |
| Server process RSS | ~11 MiB |
| HTTP funnel request, 20 sequential samples | ~2.45 ms mean |
| SQL duration aggregation, EXPLAIN ANALYZE | 0.294 ms execution |

These are development measurements, not production throughput or embedded deployment results. RSS excludes the PostgreSQL server, frontend and 1C. The SQL measurement covers the duration aggregation, not the complete funnel query.

## Scope and limitations

- Educational CRM for local deployment; no real authentication, TLS termination or public deployment configuration.
- One HTTP worker and one persistent PostgreSQL connection; no connection pool or pagination.
- CSV import and export operate on bounded in-memory payloads; the CSV serialization buffer is capped at 16 MiB.
- The 1C mirror is refreshed manually from CSV and does not synchronize deletions or changes back to PostgreSQL.
- The generated reference fixtures are project-owned synthetic data, not externally certified datasets.
- Final frontend integration, including handling nullable KPI fields and the two-file import UI, is separate from the backend acceptance suite.
- Resource optimization, large-scale load testing and single-board computer deployment are optional future experiments, not project acceptance requirements.


## Final acceptance extension

Migration `003_final_acceptance.sql` must be applied to existing databases before running the updated server. The extended acceptance suite adds CRUD, single-lead GET, role-denial checks, combined filters and NFR-01 timing (five HTTP requests per report on T1). Use `python3 acceptance.py --run --snapshot-out /tmp/T1_snapshot.csv` on a clean test database with source/status dictionaries and at least one synthetic manager. The snapshot is captured before test mutations. The earlier PASS results do not establish that the extended suite has passed; run it on the target system.
