const root = document.documentElement
const toggle = document.querySelector(".toggle")
const side = document.getElementById("side")
const narrow = matchMedia("(max-width: 860px)")

function remember(value) {
  try { localStorage.side = value } catch (e) {}
}

function sync() {
  const open = narrow.matches ? root.classList.contains("drawer") : !root.classList.contains("closed")
  toggle.setAttribute("aria-expanded", open)
  side.inert = !open
}

if (toggle) {
  toggle.addEventListener("click", () => {
    if (narrow.matches) root.classList.toggle("drawer")
    else remember(root.classList.toggle("closed") ? "closed" : "open")
    sync()
  })
  document.querySelector(".shade").addEventListener("click", () => { root.classList.remove("drawer"); sync() })
  side.addEventListener("click", e => { if (e.target.closest("a")) { root.classList.remove("drawer"); sync() } })
  document.addEventListener("keydown", e => {
    if (e.key !== "Escape" || !root.classList.contains("drawer")) return
    root.classList.remove("drawer")
    sync()
    toggle.focus()
  })
  narrow.addEventListener("change", () => { root.classList.remove("drawer"); sync() })
  sync()
  requestAnimationFrame(() => requestAnimationFrame(() => root.classList.add("ready")))
}

const heads = [...document.querySelectorAll(".docs main h2[id]")]
if (heads.length) {
  const links = [...document.querySelectorAll('.toc a, .inner a')]
  let last
  const mark = () => {
    const end = innerHeight + scrollY >= document.body.scrollHeight - 4
    const now = end ? heads.at(-1) : heads.findLast(h => h.getBoundingClientRect().top < 140) || heads[0]
    if (now === last) return
    last = now
    for (const a of links) a.classList.toggle("here", a.hash === "#" + now.id)
  }
  addEventListener("scroll", mark, { passive: true })
  mark()
}

for (const pre of document.querySelectorAll("pre")) {
  const box = document.createElement("div")
  const button = document.createElement("button")
  box.className = "code"
  button.type = "button"
  button.className = "copy"
  button.textContent = "Copy"
  button.addEventListener("click", async () => {
    try {
      await navigator.clipboard.writeText(pre.textContent)
      button.textContent = "Copied"
    } catch (e) {
      getSelection().selectAllChildren(pre)
      button.textContent = "Selected"
    }
    setTimeout(() => { button.textContent = "Copy" }, 1500)
  })
  pre.replaceWith(box)
  box.append(pre, button)
}

const clips = [...document.querySelectorAll("video")]
const seen = new Set()
const still = matchMedia("(prefers-reduced-motion: reduce)")

function play(clip) {
  if (still.matches) return
  const view = clip.closest("[data-view]")
  if (!seen.has(clip) || (view && !view.classList.contains("now"))) clip.pause()
  else if (!clip.dataset.stopped) clip.play().catch(() => {})
}

if (!still.matches) {
  const watch = new IntersectionObserver(entries => {
    for (const { target, isIntersecting } of entries) {
      if (isIntersecting) seen.add(target)
      else seen.delete(target)
      play(target)
    }
  }, { threshold: 0.25 })
  for (const clip of clips) {
    clip.controls = false
    clip.tabIndex = 0
    const toggle = () => {
      if (clip.paused) delete clip.dataset.stopped
      else clip.dataset.stopped = "yes"
      if (clip.paused) play(clip)
      else clip.pause()
    }
    clip.title = "Click to pause or play"
    clip.addEventListener("click", toggle)
    clip.addEventListener("keydown", e => {
      if (e.key !== " " && e.key !== "Enter") return
      e.preventDefault()
      toggle()
    })
    watch.observe(clip)
  }
}

const keys = [...document.querySelectorAll("[data-show]")]
if (keys.length) {
  const views = [...document.querySelectorAll("[data-view]")]
  const show = name => {
    for (const key of keys) key.classList.toggle("now", key.dataset.show === name)
    for (const view of views) view.classList.toggle("now", view.dataset.view === name)
    clips.forEach(play)
  }
  for (const key of keys) {
    key.addEventListener("click", e => {
      if (e.ctrlKey || e.metaKey || e.shiftKey) return
      e.preventDefault()
      show(key.dataset.show)
    })
  }
  document.addEventListener("keydown", e => {
    if (e.ctrlKey || e.metaKey || e.altKey || e.repeat) return
    const key = keys.find(k => k.dataset.key === e.key.toLowerCase())
    if (key) show(key.dataset.show)
  })
  show("draw")
}
