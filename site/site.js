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

const keys = [...document.querySelectorAll("[data-show]")]
if (keys.length) {
  const views = [...document.querySelectorAll("[data-view]")]
  const load = view => {
    const img = view.querySelector("img[data-src]")
    if (img) { img.src = img.dataset.src; img.removeAttribute("data-src") }
  }
  const show = name => {
    for (const key of keys) key.classList.toggle("now", key.dataset.show === name)
    for (const view of views) {
      const now = view.dataset.view === name
      view.classList.toggle("now", now)
      if (now) load(view)
    }
  }
  for (const key of keys) {
    key.addEventListener("pointerenter", () => load(views.find(v => v.dataset.view === key.dataset.show)))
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
