# NEXUS Compute Control

The NEXUS frontend is a responsive React dashboard for monitoring and submitting jobs to the NEXUS HTTP API. The current backend supports `SUM_RANGE` submissions.

Created by **Shashwat Chaudhary**.

## Local development

```bash
npm ci
npm run dev
```

Vite serves the frontend on port `5173` and proxies `/api/*` to `http://127.0.0.1:8080`, removing the `/api` prefix to match the backend routes. Start the NEXUS API server separately. To use a different local API host, set `NEXUS_API_PROXY_TARGET` before starting Vite:

```bash
NEXUS_API_PROXY_TARGET=http://127.0.0.1:8081 npm run dev
```

The dashboard uses `GET /`, `GET /jobs`, `GET /jobs/{id}`, `POST /jobs`, and `DELETE /jobs/{id}`. API errors are shown in the UI. Jobs are polled every five seconds; the backend currently keeps job state in memory.

`VITE_API_BASE_URL` sets the API base path at build time and defaults to `/api`. The Settings dialog can override it for the current browser using local storage. Direct browser-to-backend URLs require the API server to allow the frontend's origin via CORS; using the included proxy avoids that requirement.

## Production container

Build the frontend image from this directory:

```bash
docker build -t nexus-frontend .
```

The current API server binds to loopback (`127.0.0.1:8080`), so run the frontend container with host networking on Linux to let its Nginx proxy reach the API:

```bash
docker run --rm --name nexus-frontend --network host \
  -e NEXUS_API_UPSTREAM=http://127.0.0.1:8080 \
  nexus-frontend
```

Open `http://localhost` (Nginx listens on port 80). If the API is changed to bind to a non-loopback interface and is reachable on a Docker network, set `NEXUS_API_UPSTREAM` to that backend's HTTP origin instead. Nginx serves the single-page app, routes `/api/*` to the backend with the prefix removed, and falls back to `index.html` for client-side routes.

## Checks

```bash
npm run build
npm run lint
```
