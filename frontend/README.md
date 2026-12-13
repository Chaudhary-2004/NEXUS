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

Build and run the frontend image from the repository root:

```bash
docker build -t nexus-frontend ./frontend
docker run --rm --name nexus-frontend -p 8080:80 nexus-frontend
```

Open `http://localhost:8080`. The image serves the production build with Nginx and uses `/` as its URL base path. To change the frontend base path or API path at build time:

```bash
docker build \
  --build-arg VITE_BASE_PATH=/ \
  --build-arg VITE_API_BASE_URL=/api \
  -t nexus-frontend ./frontend
```

Nginx proxies `/api/*` to `NEXUS_API_UPSTREAM` (default `http://127.0.0.1:8080`), removing the `/api` prefix, and falls back to `index.html` for client-side routes. The current API server binds to loopback (`127.0.0.1:8080`), so for the API to work with the frontend container on Linux, run it with host networking:

```bash
docker run --rm --name nexus-frontend --network host nexus-frontend
```

Then open `http://localhost` (Nginx listens on port 80). For a bridged Docker deployment, set `NEXUS_API_UPSTREAM` to the API service's reachable HTTP origin and make sure the API listens on an interface reachable from the frontend container.

## Checks

```bash
npm run build
npm run lint
```
