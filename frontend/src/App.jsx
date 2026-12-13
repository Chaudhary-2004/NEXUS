import { useCallback, useEffect, useMemo, useState } from 'react'
import './App.css'

const API_DEFAULT = import.meta.env.VITE_API_BASE_URL || '/api'
const JOB_STATUSES = ['SUBMITTED', 'QUEUED', 'RUNNING', 'RETRYING', 'SUCCEEDED', 'FAILED', 'CANCELLED']

const OPERATIONS = [
  { value: 'SUM_RANGE', label: 'Sum an inclusive integer range' },
  { value: 'PYTHON_SCRIPT', label: 'Run a Python script' },
  { value: 'ML_TRAINING', label: 'Train a machine-learning model' },
  { value: 'ML_INFERENCE', label: 'Run model inference' },
  { value: 'DATA_PROCESSING', label: 'Process a dataset' },
  { value: 'NATIVE_EXECUTABLE', label: 'Run a native executable' },
  { value: 'CODE_COMPILATION', label: 'Compile source code' },
  { value: 'AUTOMATED_TESTING', label: 'Run an automated test command' },
]

const OPERATION_DESCRIPTIONS = {
  SUM_RANGE: 'Computes the sum of every integer between start and end, inclusive.',
  PYTHON_SCRIPT: 'Runs a Python script with optional command-line arguments.',
  ML_TRAINING: 'Runs a training script with a dataset and model output path.',
  ML_INFERENCE: 'Runs an inference script using a model and input file.',
  DATA_PROCESSING: 'Runs a processing script with input and output paths.',
  NATIVE_EXECUTABLE: 'Runs a compiled executable with optional arguments.',
  CODE_COMPILATION: 'Compiles a source file into an executable.',
  AUTOMATED_TESTING: 'Runs a test command from the selected working directory.',
}

function splitList(value) {
  return value.split(',').map((item) => item.trim()).filter(Boolean)
}

const icons = {
  activity: <><path d="M3 12h4l3-8 4 16 3-8h4" /></>,
  arrow: <><path d="M7 17 17 7M7 7h10v10" /></>,
  check: <><path d="m5 12 4 4L19 6" /></>,
  chevron: <><path d="m9 18 6-6-6-6" /></>,
  close: <><path d="m18 6-12 12M6 6l12 12" /></>,
  cpu: <><rect x="6" y="6" width="12" height="12" rx="2" /><path d="M9 9h6v6H9zM9 1v3m6-3v3M9 20v3m6-3v3M1 9h3m-3 6h3m16-6h3m-3 6h3" /></>,
  filter: <><path d="M4 7h16M7 12h10m-7 5h4" /><circle cx="8" cy="7" r="2" /><circle cx="15" cy="12" r="2" /></>,
  grid: <><rect x="3" y="3" width="8" height="8" rx="2" /><rect x="13" y="3" width="8" height="5" rx="2" /><rect x="13" y="10" width="8" height="11" rx="2" /><rect x="3" y="13" width="8" height="8" rx="2" /></>,
  plus: <><path d="M12 5v14m-7-7h14" /></>,
  refresh: <><path d="M20 7v5h-5M4 17v-5h5" /><path d="M5.6 9a7 7 0 0 1 11.6-2L20 12M4 12l2.8 5a7 7 0 0 0 11.6-2" /></>,
  search: <><circle cx="11" cy="11" r="7" /><path d="m20 20-4-4" /></>,
  settings: <><path d="M12 8a4 4 0 1 0 0 8 4 4 0 0 0 0-8Z" /><path d="m19.4 15 .1.1 1.4 1.1-1.4 2.4-1.7-.7a8 8 0 0 1-1.8 1l-.3 1.8h-2.8l-.3-1.8a8 8 0 0 1-1.8-1l-1.7.7-1.4-2.4 1.4-1.1a7 7 0 0 1 0-2l-1.4-1.1 1.4-2.4 1.7.7a8 8 0 0 1 1.8-1l.3-1.8h2.8l.3 1.8a8 8 0 0 1 1.8 1l1.7-.7 1.4 2.4-1.4 1.1a7 7 0 0 1 0 2Z" /></>,
  sun: <><circle cx="12" cy="12" r="4" /><path d="M12 2v2m0 16v2M4.93 4.93l1.42 1.42m11.3 11.3 1.42 1.42M2 12h2m16 0h2M4.93 19.07l1.42-1.42m11.3-11.3 1.42-1.42" /></>,
  moon: <><path d="M20.9 13A9 9 0 0 1 11 3.1 9 9 0 1 0 20.9 13Z" /></>,
  terminal: <><path d="m4 17 6-6-6-6m8 14h8" /></>,
  warning: <><path d="M10.3 3.9 2.5 17.4A1.8 1.8 0 0 0 4 20h16a1.8 1.8 0 0 0 1.5-2.6L13.7 3.9a2 2 0 0 0-3.4 0Z" /><path d="M12 9v4m0 4h.01" /></>,
}

function Icon({ name, size = 18, className = '' }) {
  return (
    <svg className={className} width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.7" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
      {icons[name]}
    </svg>
  )
}

async function apiRequest(baseUrl, path, options = {}) {
  const response = await fetch(`${baseUrl.replace(/\/$/, '')}${path}`, {
    ...options,
    headers: {
      ...(options.body ? { 'Content-Type': 'application/json' } : {}),
      ...options.headers,
    },
  })
  const body = await response.json().catch(() => ({}))
  if (!response.ok) {
    throw new Error(body.error || `Request failed (${response.status})`)
  }
  return body
}

function formatTime(value) {
  if (!value) return '—'
  return new Intl.DateTimeFormat(undefined, { hour: '2-digit', minute: '2-digit', second: '2-digit' }).format(value)
}

function rangeSize(start, end) {
  const first = Number(start)
  const last = Number(end)
  if (!Number.isSafeInteger(first) || !Number.isSafeInteger(last) || last < first) return '—'
  return (BigInt(last) - BigInt(first) + 1n).toString()
}

function StatusBadge({ status }) {
  const normalized = (status || 'UNKNOWN').toLowerCase()
  return <span className={`status-badge status-${normalized}`}><span className="status-dot" />{status || 'UNKNOWN'}</span>
}

function getResultPreview(job) {
  if (job.result !== null && job.result !== undefined) {
    const numericResult = Number(job.result)
    if (Number.isFinite(numericResult)) return numericResult.toLocaleString()
  }

  const preview = [job.output, job.stderr, job.execution_error, job.error]
    .find((value) => typeof value === 'string' && value.trim())
    ?.trim()

  if (!preview) {
    const outputFile = Array.isArray(job.output_files)
      ? job.output_files.find((file) => typeof file === 'string' && file.trim())
      : undefined
    if (outputFile) return `Generated: ${outputFile}`

    return ['SUBMITTED', 'QUEUED', 'RUNNING', 'RETRYING'].includes(job.status)
      ? 'No output yet'
      : 'No output'
  }

  const singleLine = preview.replace(/\s+/g, ' ')
  return singleLine.length > 72 ? `${singleLine.slice(0, 69)}…` : singleLine
}

function EmptyState({ onCreate }) {
  return (
    <div className="empty-state">
      <div className="empty-icon"><Icon name="cpu" size={24} /></div>
      <h3>No jobs yet</h3>
      <p>Submit a compute job to see execution progress and results here.</p>
      <button className="button button-primary button-small" onClick={onCreate}><Icon name="plus" size={16} /> Create your first job</button>
    </div>
  )
}

function JobTable({ jobs, onSelect, onCreate, compact = false }) {
  if (!jobs.length) return <EmptyState onCreate={onCreate} />
  return (
    <div className={`table-wrap ${compact ? 'table-compact' : ''}`}>
      <table>
        <thead>
          <tr><th>Job ID</th><th>Operation</th><th>Status</th><th>Result</th><th>Attempts</th><th /></tr>
        </thead>
        <tbody>
          {jobs.map((job) => (
            <tr key={job.job_id} onClick={() => onSelect(job)} tabIndex={0} onKeyDown={(event) => event.key === 'Enter' && onSelect(job)}>
              <td><span className="job-id">{job.job_id}</span></td>
              <td><span className="operation-label"><span className="operation-icon"><Icon name="terminal" size={15} /></span>{job.operation || 'UNKNOWN'}</span></td>
              <td><StatusBadge status={job.status} /></td>
              <td className="result-cell" title={getResultPreview(job)}>{getResultPreview(job)}</td>
              <td className="attempt-cell">{job.attempt_count ?? 0}</td>
              <td className="row-chevron"><Icon name="chevron" size={16} /></td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  )
}

function MetricCard({ label, value, detail, icon, accent }) {
  return (
    <article className="metric-card">
      <div className={`metric-icon ${accent}`}><Icon name={icon} size={19} /></div>
      <div className="metric-label">{label}</div>
      <div className="metric-value">{value}</div>
      <div className="metric-detail">{detail}</div>
    </article>
  )
}

function App() {
  const [page, setPage] = useState('overview')
  const [jobs, setJobs] = useState([])
  const [server, setServer] = useState(null)
  const [connection, setConnection] = useState('connecting')
  const [lastUpdated, setLastUpdated] = useState(null)
  const [error, setError] = useState('')
  const [refreshing, setRefreshing] = useState(false)
  const [theme, setTheme] = useState(() => localStorage.getItem('nexus-theme') || 'dark')
  const [apiBaseUrl, setApiBaseUrl] = useState(() => localStorage.getItem('nexus-api-url') || API_DEFAULT)
  const [apiDraft, setApiDraft] = useState(() => localStorage.getItem('nexus-api-url') || API_DEFAULT)
  const [settingsOpen, setSettingsOpen] = useState(false)
  const [createOpen, setCreateOpen] = useState(false)
  const [selectedJob, setSelectedJob] = useState(null)
  const [search, setSearch] = useState('')
  const [statusFilter, setStatusFilter] = useState('ALL')
  const [operation, setOperation] = useState('SUM_RANGE')
  const [jobForm, setJobForm] = useState({
    start: '1',
    end: '100',
    script_path: '',
    arguments: '',
    dataset_path: '',
    model_output_path: '',
    parameters: '',
    model_path: '',
    input_path: '',
    output_path: '',
    executable_path: '',
    source_path: '',
    compiler: '/usr/bin/g++',
    test_command: '',
    working_directory: '',
  })
  const [submitting, setSubmitting] = useState(false)
  const [actionError, setActionError] = useState('')
  const [toast, setToast] = useState('')

  const refresh = useCallback(async (quiet = false) => {
    if (!quiet) setRefreshing(true)
    try {
      const [health, result] = await Promise.all([
        apiRequest(apiBaseUrl, '/'),
        apiRequest(apiBaseUrl, '/jobs'),
      ])
      setServer(health)
      setJobs(Array.isArray(result.jobs) ? result.jobs : [])
      setConnection('online')
      setError('')
      setLastUpdated(new Date())
    } catch (requestError) {
      setConnection('offline')
      setError(requestError.message)
    } finally {
      if (!quiet) setRefreshing(false)
    }
  }, [apiBaseUrl])

  useEffect(() => {
    const initialRequest = window.setTimeout(() => refresh(true), 0)
    const timer = window.setInterval(() => refresh(true), 5000)
    return () => {
      window.clearTimeout(initialRequest)
      window.clearInterval(timer)
    }
  }, [refresh])

  useEffect(() => {
    document.documentElement.dataset.theme = theme
    localStorage.setItem('nexus-theme', theme)
  }, [theme])

  useEffect(() => {
    if (!toast) return undefined
    const timer = window.setTimeout(() => setToast(''), 3500)
    return () => window.clearTimeout(timer)
  }, [toast])

  const counts = useMemo(() => jobs.reduce((result, job) => {
    const status = (job.status || '').toUpperCase()
    result.total += 1
    result[status] = (result[status] || 0) + 1
    return result
  }, { total: 0 }), [jobs])

  const visibleJobs = useMemo(() => jobs.filter((job) => {
    const matchesStatus = statusFilter === 'ALL' || job.status === statusFilter
    const matchesSearch = `${job.job_id} ${job.status} ${job.operation || 'UNKNOWN'}`.toLowerCase().includes(search.toLowerCase())
    return matchesStatus && matchesSearch
  }), [jobs, search, statusFilter])

  const recentJobs = [...jobs].reverse().slice(0, 5)

  function updateJobForm(key, value) {
    setJobForm((current) => ({ ...current, [key]: value }))
  }

  function requiredValue(key, label) {
    const value = jobForm[key].trim()
    if (!value) throw new Error(`${label} is required.`)
    return value
  }

  async function submitJob(event) {
    event.preventDefault()
    setActionError('')

    let payload
    try {
      switch (operation) {
        case 'SUM_RANGE': {
          const startValue = Number(jobForm.start)
          const endValue = Number(jobForm.end)
          if (!Number.isSafeInteger(startValue) || !Number.isSafeInteger(endValue)) {
            throw new Error('Enter whole numbers within the safe integer range.')
          }
          if (startValue > endValue) {
            throw new Error('The start value must be less than or equal to the end value.')
          }
          payload = { operation, start: startValue, end: endValue }
          break
        }
        case 'PYTHON_SCRIPT':
          payload = {
            operation,
            script_path: requiredValue('script_path', 'Script path'),
            arguments: splitList(jobForm.arguments),
          }
          break
        case 'ML_TRAINING':
          payload = {
            operation,
            script_path: requiredValue('script_path', 'Script path'),
            dataset_path: requiredValue('dataset_path', 'Dataset path'),
            model_output_path: requiredValue('model_output_path', 'Model output path'),
            parameters: splitList(jobForm.parameters),
          }
          break
        case 'ML_INFERENCE':
          payload = {
            operation,
            script_path: requiredValue('script_path', 'Script path'),
            model_path: requiredValue('model_path', 'Model path'),
            input_path: requiredValue('input_path', 'Input path'),
          }
          break
        case 'DATA_PROCESSING':
          payload = {
            operation,
            script_path: requiredValue('script_path', 'Script path'),
            input_path: requiredValue('input_path', 'Input path'),
            output_path: requiredValue('output_path', 'Output path'),
          }
          break
        case 'NATIVE_EXECUTABLE':
          payload = {
            operation,
            executable_path: requiredValue('executable_path', 'Executable path'),
            arguments: splitList(jobForm.arguments),
          }
          break
        case 'CODE_COMPILATION':
          payload = {
            operation,
            source_path: requiredValue('source_path', 'Source path'),
            output_path: requiredValue('output_path', 'Output path'),
            compiler: requiredValue('compiler', 'Compiler'),
          }
          break
        case 'AUTOMATED_TESTING':
          payload = {
            operation,
            test_command: requiredValue('test_command', 'Test command'),
            working_directory: requiredValue('working_directory', 'Working directory'),
          }
          break
        default:
          throw new Error('Select a supported operation.')
      }
    } catch (validationError) {
      setActionError(validationError.message)
      return
    }

    setSubmitting(true)
    try {
      const result = await apiRequest(apiBaseUrl, '/jobs', {
        method: 'POST',
        body: JSON.stringify(payload),
      })
      setCreateOpen(false)
      setToast(`Job ${result.job_id} submitted`)
      setPage('jobs')
      await refresh(true)
    } catch (requestError) {
      setActionError(requestError.message)
    } finally {
      setSubmitting(false)
    }
  }

  async function cancelJob(job) {
    setActionError('')
    try {
      await apiRequest(apiBaseUrl, `/jobs/${encodeURIComponent(job.job_id)}`, { method: 'DELETE' })
      setToast(`${job.job_id} cancelled`)
      setSelectedJob(null)
      await refresh(true)
    } catch (requestError) {
      setActionError(requestError.message)
    }
  }

  async function openJob(job) {
    setSelectedJob({ ...job, loading: true })
    setActionError('')
    try {
      const detail = await apiRequest(apiBaseUrl, `/jobs/${encodeURIComponent(job.job_id)}`)
      setSelectedJob(detail)
    } catch (requestError) {
      setSelectedJob({ ...job, detailError: requestError.message })
    }
  }

  function saveSettings(event) {
    event.preventDefault()
    const normalized = apiDraft.trim().replace(/\/$/, '')
    if (!normalized) return
    setApiBaseUrl(normalized)
    localStorage.setItem('nexus-api-url', normalized)
    setSettingsOpen(false)
    setConnection('connecting')
    setToast('API endpoint updated')
  }

  function openSettings() {
    setApiDraft(apiBaseUrl)
    setSettingsOpen(true)
  }

  const activeCount = (counts.RUNNING || 0) + (counts.QUEUED || 0) + (counts.SUBMITTED || 0) + (counts.RETRYING || 0)
  const canCancel = selectedJob && ['SUBMITTED', 'QUEUED', 'RETRYING'].includes(selectedJob.status)

  return (
    <div className="app-shell">
      <aside className="sidebar">
        <a className="brand" href="#" onClick={(event) => { event.preventDefault(); setPage('overview') }}>
          <span className="brand-mark"><span /><span /><span /></span>
          <span className="brand-name">NEXUS<span className="brand-period">.</span><small>COMPUTE CONTROL</small></span>
        </a>
        <div className="sidebar-section-label">WORKSPACE</div>
        <nav className="main-nav" aria-label="Main navigation">
          <button className={`nav-item ${page === 'overview' ? 'active' : ''}`} onClick={() => setPage('overview')}><Icon name="grid" /> Overview</button>
          <button className={`nav-item ${page === 'jobs' ? 'active' : ''}`} onClick={() => setPage('jobs')}><Icon name="terminal" /> Jobs <span className="nav-count">{jobs.length}</span></button>
        </nav>
        <div className="sidebar-spacer" />
        <div className="sidebar-status">
          <div className="sidebar-status-head"><span className={`connection-dot ${connection}`} /> Engine status <span className="sidebar-status-value">{connection === 'online' ? 'Online' : connection === 'offline' ? 'Offline' : 'Checking'}</span></div>
          <div className="sidebar-status-sub">{server?.server || 'NEXUS'} API · {connection === 'online' ? 'Connected' : 'Waiting for API'}</div>
        </div>
        <button className="nav-item settings-link" onClick={() => setSettingsOpen(true)}><Icon name="settings" /> Settings</button>
        <div className="sidebar-footer"><span className="footer-avatar">SC</span><span className="footer-user">Shashwat Chaudhary<small>Creator</small></span><button className="icon-button footer-theme" onClick={() => setTheme(theme === 'dark' ? 'light' : 'dark')} aria-label={`Switch to ${theme === 'dark' ? 'light' : 'dark'} theme`}><Icon name={theme === 'dark' ? 'sun' : 'moon'} size={17} /></button></div>
      </aside>

      <main className="main-content">
        <header className="topbar">
          <div className="breadcrumbs"><span>Workspace</span><Icon name="chevron" size={14} /><strong>{page === 'overview' ? 'Overview' : 'Jobs'}</strong></div>
          <div className="topbar-actions">
            <span className="updated-label">{lastUpdated ? `Updated ${formatTime(lastUpdated)}` : 'Connecting to API'}</span>
            <button className="icon-button" onClick={openSettings} aria-label="Open settings"><Icon name="settings" size={17} /></button>
            <button className={`icon-button refresh-button ${refreshing ? 'spinning' : ''}`} onClick={() => refresh()} aria-label="Refresh data"><Icon name="refresh" size={17} /></button>
            <button className="button button-primary button-small top-create" onClick={() => { setActionError(''); setCreateOpen(true) }}><Icon name="plus" size={16} /> New job</button>
          </div>
        </header>

        <div className="page-content">
          {connection === 'offline' && (
            <div className="connection-banner"><Icon name="warning" size={18} /><div><strong>Unable to reach the NEXUS API</strong><span>{error}. Check that the backend is running and the API base URL is correct.</span></div><button className="text-button" onClick={openSettings}>Configure API</button></div>
          )}

          {page === 'overview' ? (
            <>
              <section className="page-heading">
                <div><div className="eyebrow"><span className="eyebrow-line" /> SYSTEM OVERVIEW</div><h1>Compute at a glance<span className="heading-period">.</span></h1><p>Monitor job execution across your NEXUS environment.</p></div>
                <div className={`engine-pill ${connection}`}><span className="connection-dot" />{connection === 'online' ? 'ENGINE OPERATIONAL' : connection === 'offline' ? 'ENGINE UNAVAILABLE' : 'CONNECTING'}</div>
              </section>

              <section className="metric-grid" aria-label="Job metrics">
                <MetricCard label="Total jobs" value={counts.total} detail="All-time in this session" icon="terminal" accent="accent-purple" />
                <MetricCard label="In progress" value={activeCount} detail={`${counts.RUNNING || 0} currently running`} icon="activity" accent="accent-blue" />
                <MetricCard label="Completed" value={counts.SUCCEEDED || 0} detail="Successfully executed" icon="check" accent="accent-green" />
                <MetricCard label="Failed" value={counts.FAILED || 0} detail="Require attention" icon="warning" accent="accent-orange" />
              </section>

              <section className="overview-grid">
                <article className="panel status-panel">
                  <div className="panel-heading"><div><h2>Execution status</h2><p>Current distribution across all jobs</p></div><span className="panel-tag"><span className="live-dot" /> LIVE</span></div>
                  <div className="status-total"><strong>{counts.total}</strong><span>jobs tracked</span></div>
                  <div className="status-bars">
                    {JOB_STATUSES.filter((status) => status !== 'SUBMITTED').map((status) => {
                      const count = counts[status] || 0
                      const percentage = counts.total ? Math.round((count / counts.total) * 100) : 0
                      return <div className="status-bar-row" key={status}><div className="status-bar-label"><span className={`bar-dot bar-${status.toLowerCase()}`} />{status}<strong>{count}</strong></div><div className="bar-track"><span className={`bar-fill bar-${status.toLowerCase()}`} style={{ width: `${percentage}%` }} /></div></div>
                    })}
                  </div>
                  <div className="panel-footnote"><Icon name="activity" size={15} /> Status refreshes automatically every 5 seconds</div>
                </article>
                <article className="panel capability-panel">
                  <div className="panel-heading"><div><h2>Execution environment</h2><p>Connected compute service</p></div><span className="node-glyph"><Icon name="cpu" size={18} /></span></div>
                  <div className="environment-card">
                    <div className="environment-orbit"><div className="orbit-ring" /><div className="environment-center"><Icon name="cpu" size={25} /></div><span className="orbit-node node-a" /><span className="orbit-node node-b" /><span className="orbit-node node-c" /></div>
                    <div className="environment-name">NEXUS Core</div>
                    <div className="environment-description">{connection === 'online' ? 'Local worker pool connected' : 'Waiting for the local API service'}</div>
                    <div className="environment-meta"><span><span className={`connection-dot ${connection}`} />{connection === 'online' ? 'HEALTHY' : connection.toUpperCase()}</span><span>HTTP API</span></div>
                  </div>
                  <div className="environment-note"><span className="note-icon"><Icon name="terminal" size={16} /></span><span><strong>Available operation</strong><small>8 job operation types available</small></span><Icon name="check" className="note-check" size={16} /></div>
                </article>
              </section>

              <section className="panel recent-panel">
                <div className="panel-heading recent-heading"><div><h2>Recent jobs</h2><p>Your latest submitted work</p></div><button className="text-button" onClick={() => setPage('jobs')}>View all jobs <Icon name="arrow" size={15} /></button></div>
                <JobTable jobs={recentJobs} onSelect={openJob} onCreate={() => setCreateOpen(true)} compact />
              </section>
            </>
          ) : (
            <>
              <section className="page-heading jobs-heading">
                <div><div className="eyebrow"><span className="eyebrow-line" /> JOB MANAGEMENT</div><h1>Job queue<span className="heading-period">.</span></h1><p>Submit, inspect, and manage distributed compute jobs.</p></div>
                <button className="button button-primary" onClick={() => { setActionError(''); setCreateOpen(true) }}><Icon name="plus" size={17} /> Create job</button>
              </section>
              <section className="job-summary-row">
                <div className="job-summary"><span className="summary-mark summary-total"><Icon name="grid" size={17} /></span><span><small>Total jobs</small><strong>{counts.total}</strong></span></div>
                <div className="job-summary"><span className="summary-mark summary-running"><Icon name="activity" size={17} /></span><span><small>Active</small><strong>{activeCount}</strong></span></div>
                <div className="job-summary"><span className="summary-mark summary-success"><Icon name="check" size={17} /></span><span><small>Succeeded</small><strong>{counts.SUCCEEDED || 0}</strong></span></div>
                <div className="job-summary"><span className="summary-mark summary-failed"><Icon name="warning" size={17} /></span><span><small>Failed</small><strong>{counts.FAILED || 0}</strong></span></div>
              </section>
              <section className="panel jobs-panel">
                <div className="jobs-toolbar"><div><h2>All jobs <span className="count-chip">{visibleJobs.length}</span></h2><p>Job status and execution results</p></div><div className="table-controls">
                  <label className="search-field"><Icon name="search" size={16} /><input value={search} onChange={(event) => setSearch(event.target.value)} placeholder="Search jobs..." aria-label="Search jobs" /></label>
                  <label className="filter-field"><Icon name="filter" size={15} /><select value={statusFilter} onChange={(event) => setStatusFilter(event.target.value)} aria-label="Filter by status"><option value="ALL">All statuses</option>{JOB_STATUSES.map((status) => <option key={status}>{status}</option>)}</select></label>
                </div></div>
                <JobTable jobs={visibleJobs} onSelect={openJob} onCreate={() => setCreateOpen(true)} />
                {visibleJobs.length > 0 && <div className="table-footer"><span>Showing <strong>{visibleJobs.length}</strong> of <strong>{jobs.length}</strong> jobs</span><span><span className="live-dot" /> Auto-refreshing</span></div>}
              </section>
              <div className="jobs-note"><Icon name="terminal" size={16} /><span>New submissions support <strong>8 operation types</strong>.</span><button className="text-button" onClick={() => setCreateOpen(true)}>Submit a job <Icon name="chevron" size={14} /></button></div>
            </>
          )}
          <footer className="page-footer"><span>NEXUS <b>·</b> DISTRIBUTED COMPUTE ENGINE</span><span className="creator-credit">Created by <strong>Shashwat Chaudhary</strong></span><span>API {connection === 'online' ? 'CONNECTED' : connection.toUpperCase()} <span className={`connection-dot ${connection}`} /></span></footer>
        </div>
      </main>

      {createOpen && <div className="modal-backdrop" onMouseDown={(event) => event.target === event.currentTarget && setCreateOpen(false)}><section className="modal-card" role="dialog" aria-modal="true" aria-labelledby="create-title">
        <div className="modal-header"><div><div className="eyebrow"><span className="eyebrow-line" /> NEW EXECUTION</div><h2 id="create-title">Create a job</h2><p>Submit work to your NEXUS compute engine.</p></div><button className="icon-button" onClick={() => setCreateOpen(false)} aria-label="Close dialog"><Icon name="close" /></button></div>
        <form onSubmit={submitJob}>
          <div className="form-field"><label htmlFor="operation">Operation</label><div className="operation-select"><span className="operation-icon"><Icon name="terminal" size={16} /></span><select id="operation" value={operation} onChange={(event) => { setOperation(event.target.value); setActionError('') }}>{OPERATIONS.map((item) => <option key={item.value} value={item.value}>{item.value} — {item.label}</option>)}</select><span className="supported-label">SUPPORTED</span></div><small>{OPERATION_DESCRIPTIONS[operation]}</small></div>
          {operation === 'SUM_RANGE' && <>
            <div className="range-fields"><div className="form-field"><label htmlFor="range-start">Start value</label><input id="range-start" type="number" step="1" value={jobForm.start} onChange={(event) => updateJobForm('start', event.target.value)} required /></div><div className="range-separator">→</div><div className="form-field"><label htmlFor="range-end">End value</label><input id="range-end" type="number" step="1" value={jobForm.end} onChange={(event) => updateJobForm('end', event.target.value)} required /></div></div>
            <div className="range-preview"><Icon name="activity" size={16} /><span>Inclusive range contains <strong>{rangeSize(jobForm.start, jobForm.end)}</strong> values</span></div>
          </>}
          {operation === 'PYTHON_SCRIPT' && <>
            <div className="form-field"><label htmlFor="script-path">Python script path</label><input id="script-path" value={jobForm.script_path} onChange={(event) => updateJobForm('script_path', event.target.value)} placeholder="/absolute/path/to/script.py" required /></div>
            <div className="form-field"><label htmlFor="script-args">Arguments (comma-separated, optional)</label><input id="script-args" value={jobForm.arguments} onChange={(event) => updateJobForm('arguments', event.target.value)} placeholder="arg1, arg2, arg3" /></div>
          </>}
          {operation === 'ML_TRAINING' && <>
            <div className="form-field"><label htmlFor="train-script">Training script path</label><input id="train-script" value={jobForm.script_path} onChange={(event) => updateJobForm('script_path', event.target.value)} placeholder="/absolute/path/train.py" required /></div>
            <div className="form-field"><label htmlFor="dataset-path">Dataset path</label><input id="dataset-path" value={jobForm.dataset_path} onChange={(event) => updateJobForm('dataset_path', event.target.value)} placeholder="/absolute/path/dataset.csv" required /></div>
            <div className="form-field"><label htmlFor="model-output-path">Model output path</label><input id="model-output-path" value={jobForm.model_output_path} onChange={(event) => updateJobForm('model_output_path', event.target.value)} placeholder="/absolute/path/model.pkl" required /></div>
            <div className="form-field"><label htmlFor="train-parameters">Parameters (comma-separated, optional)</label><input id="train-parameters" value={jobForm.parameters} onChange={(event) => updateJobForm('parameters', event.target.value)} placeholder="epochs=10, batch_size=32" /></div>
          </>}
          {operation === 'ML_INFERENCE' && <>
            <div className="form-field"><label htmlFor="infer-script">Inference script path</label><input id="infer-script" value={jobForm.script_path} onChange={(event) => updateJobForm('script_path', event.target.value)} placeholder="/absolute/path/infer.py" required /></div>
            <div className="form-field"><label htmlFor="infer-model">Model path</label><input id="infer-model" value={jobForm.model_path} onChange={(event) => updateJobForm('model_path', event.target.value)} placeholder="/absolute/path/model.pkl" required /></div>
            <div className="form-field"><label htmlFor="infer-input">Input path</label><input id="infer-input" value={jobForm.input_path} onChange={(event) => updateJobForm('input_path', event.target.value)} placeholder="/absolute/path/input.csv" required /></div>
          </>}
          {operation === 'DATA_PROCESSING' && <>
            <div className="form-field"><label htmlFor="process-script">Processing script path</label><input id="process-script" value={jobForm.script_path} onChange={(event) => updateJobForm('script_path', event.target.value)} placeholder="/absolute/path/process.py" required /></div>
            <div className="form-field"><label htmlFor="process-input">Input path</label><input id="process-input" value={jobForm.input_path} onChange={(event) => updateJobForm('input_path', event.target.value)} placeholder="/absolute/path/input.csv" required /></div>
            <div className="form-field"><label htmlFor="process-output">Output path</label><input id="process-output" value={jobForm.output_path} onChange={(event) => updateJobForm('output_path', event.target.value)} placeholder="/absolute/path/output.csv" required /></div>
          </>}
          {operation === 'NATIVE_EXECUTABLE' && <>
            <div className="form-field"><label htmlFor="executable-path">Executable path</label><input id="executable-path" value={jobForm.executable_path} onChange={(event) => updateJobForm('executable_path', event.target.value)} placeholder="/absolute/path/to/program" required /></div>
            <div className="form-field"><label htmlFor="native-args">Arguments (comma-separated, optional)</label><input id="native-args" value={jobForm.arguments} onChange={(event) => updateJobForm('arguments', event.target.value)} placeholder="arg1, arg2, arg3" /></div>
          </>}
          {operation === 'CODE_COMPILATION' && <>
            <div className="form-field"><label htmlFor="source-path">Source file path</label><input id="source-path" value={jobForm.source_path} onChange={(event) => updateJobForm('source_path', event.target.value)} placeholder="/absolute/path/main.cpp" required /></div>
            <div className="form-field"><label htmlFor="compile-output">Output executable path</label><input id="compile-output" value={jobForm.output_path} onChange={(event) => updateJobForm('output_path', event.target.value)} placeholder="/absolute/path/program" required /></div>
            <div className="form-field"><label htmlFor="compiler">Compiler</label><input id="compiler" value={jobForm.compiler} onChange={(event) => updateJobForm('compiler', event.target.value)} placeholder="/usr/bin/g++" required /></div>
          </>}
          {operation === 'AUTOMATED_TESTING' && <>
            <div className="form-field"><label htmlFor="test-command">Test command</label><input id="test-command" value={jobForm.test_command} onChange={(event) => updateJobForm('test_command', event.target.value)} placeholder="./run_tests.sh" required /></div>
            <div className="form-field"><label htmlFor="working-directory">Working directory</label><input id="working-directory" value={jobForm.working_directory} onChange={(event) => updateJobForm('working_directory', event.target.value)} placeholder="/absolute/path/to/project" required /></div>
          </>}
          {actionError && <div className="form-error"><Icon name="warning" size={16} />{actionError}</div>}
          <div className="modal-actions"><button type="button" className="button button-quiet" onClick={() => setCreateOpen(false)}>Cancel</button><button type="submit" className="button button-primary" disabled={submitting}><Icon name="plus" size={16} />{submitting ? 'Submitting…' : 'Submit job'}</button></div>
        </form>
      </section></div>}

      {selectedJob && <div className="drawer-backdrop" onMouseDown={(event) => event.target === event.currentTarget && setSelectedJob(null)}><aside className="job-drawer" role="dialog" aria-modal="true" aria-labelledby="detail-title">
        <div className="drawer-header"><div><div className="eyebrow"><span className="eyebrow-line" /> JOB DETAILS</div><h2 id="detail-title">{selectedJob.job_id}</h2></div><button className="icon-button" onClick={() => setSelectedJob(null)} aria-label="Close details"><Icon name="close" /></button></div>
        {selectedJob.loading ? <div className="drawer-loading"><span className="loader" /> Loading job details…</div> : <>
          <div className="detail-status"><span>Execution status</span><StatusBadge status={selectedJob.status} /></div>
          {selectedJob.detailError && <div className="form-error"><Icon name="warning" size={16} />{selectedJob.detailError}</div>}
          <div className="detail-grid"><div><span>Operation</span><strong>{selectedJob.operation || 'UNKNOWN'}</strong></div><div><span>Attempts</span><strong>{selectedJob.attempt_count ?? 0}</strong></div><div><span>Worker</span><strong>{selectedJob.worker_id || '—'}</strong></div><div><span>Exit code</span><strong>{selectedJob.exit_code ?? '—'}</strong></div></div>
          {selectedJob.result !== null && selectedJob.result !== undefined && <div className="detail-section"><h3>Numeric result</h3><div className="result-box"><strong>{Number(selectedJob.result).toLocaleString()}</strong></div></div>}
          <div className="detail-section"><h3>{selectedJob.operation === 'CODE_COMPILATION' ? 'Compilation output' : 'Standard output'}</h3><pre className="output-box">{typeof selectedJob.output === 'string' && selectedJob.output.length ? selectedJob.output : 'No output captured.'}</pre></div>
          <div className="detail-section"><h3>Standard error</h3><pre className="output-box">{typeof selectedJob.stderr === 'string' && selectedJob.stderr.length ? selectedJob.stderr : 'No error output captured.'}</pre></div>
          {[...new Set([selectedJob.execution_error, selectedJob.error].filter((value) => typeof value === 'string' && value.trim()))].length > 0 && <div className="detail-section"><h3>Execution errors</h3>{[...new Set([selectedJob.execution_error, selectedJob.error].filter((value) => typeof value === 'string' && value.trim()))].map((message) => <pre className="error-box" key={message}>{message}</pre>)}</div>}
          {Array.isArray(selectedJob.output_files) && selectedJob.output_files.length > 0 && <div className="detail-section"><h3>Generated output files</h3><ul className="output-files">{selectedJob.output_files.map((file, index) => <li key={`${file}-${index}`}>{file}</li>)}</ul></div>}
          <div className="drawer-bottom"><span>Details are fetched live from the API.</span>{canCancel && <button className="button button-danger" onClick={() => cancelJob(selectedJob)}><Icon name="close" size={16} /> Cancel job</button>}</div>
        </>}
      </aside></div>}

      {settingsOpen && <div className="modal-backdrop" onMouseDown={(event) => event.target === event.currentTarget && setSettingsOpen(false)}><section className="modal-card settings-modal" role="dialog" aria-modal="true" aria-labelledby="settings-title">
        <div className="modal-header"><div><div className="eyebrow"><span className="eyebrow-line" /> PREFERENCES</div><h2 id="settings-title">Workspace settings</h2><p>Configure how this dashboard connects to NEXUS.</p></div><button className="icon-button" onClick={() => setSettingsOpen(false)} aria-label="Close settings"><Icon name="close" /></button></div>
        <form onSubmit={saveSettings}>
          <div className="form-field"><label htmlFor="api-url">API base URL</label><input id="api-url" type="text" value={apiDraft} onChange={(event) => setApiDraft(event.target.value)} placeholder="/api" /><small>Use <code>/api</code> when running behind the included proxy, or an API URL permitted by your server's CORS policy.</small></div>
          <div className="form-field"><label>Appearance</label><div className="theme-options"><button type="button" className={`theme-option ${theme === 'dark' ? 'selected' : ''}`} onClick={() => setTheme('dark')}><Icon name="moon" size={17} /> Dark</button><button type="button" className={`theme-option ${theme === 'light' ? 'selected' : ''}`} onClick={() => setTheme('light')}><Icon name="sun" size={17} /> Light</button></div></div>
          <div className="modal-actions"><button type="button" className="button button-quiet" onClick={() => setSettingsOpen(false)}>Cancel</button><button type="submit" className="button button-primary">Save settings</button></div>
        </form>
      </section></div>}

      {toast && <div className="toast"><span className="toast-check"><Icon name="check" size={15} /></span>{toast}</div>}
    </div>
  )
}

export default App