// Builds the site into ../_site. The docs pages come from the Markdown files
// in ../docs, so the website and GitHub always say the same.
import { execFileSync } from 'node:child_process'
import { cpSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { Marked } from 'marked'

process.chdir(import.meta.dirname)
const out = '../_site'
const site = 'https://lakshitha1629.github.io/PlayoutForge/'
const repo = 'https://github.com/lakshitha1629/PlayoutForge'
const author = { '@type': 'Person', name: 'Lakshitha Perera', url: 'https://lakshitha1629.github.io/' }
const { version } = JSON.parse(readFileSync('../buildspec.json', 'utf8'))

const docs = [
  {
    file: 'INSTALL.md', slug: 'install', label: 'Installation',
    title: 'Install PlayoutForge, a playout plugin for OBS Studio',
    description: 'How to install, update and remove the PlayoutForge plugin in OBS Studio on Windows, with fixes for common problems.',
  },
  {
    file: 'USER_GUIDE.md', slug: 'user-guide', label: 'User guide',
    title: 'User guide: playlists, trimming, schedule | PlayoutForge',
    description: 'Build and trim playlists, schedule events, restart failed streams and resume after a crash with PlayoutForge for OBS Studio.',
  },
  {
    file: '24_7_STREAM.md', slug: '24-7-stream', label: 'Run a 24/7 stream',
    title: 'How to run a 24/7 stream with OBS Studio | PlayoutForge',
    description: 'Keep a channel on air all day with OBS Studio: a repeating playlist, automatic stream restart, Windows settings and a rehearsal.',
  },
  {
    file: 'SCHEDULE_VIDEOS.md', slug: 'schedule-videos', label: 'Schedule videos in OBS',
    title: 'How to schedule videos in OBS Studio | PlayoutForge',
    description: 'Start a playlist of videos in OBS Studio at a set time, once, daily or weekly, with a free plugin. Step by step.',
  },
]

const css = readFileSync('site.css', 'utf8')
const escape = (text) => text.replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c])

/** Dates of the first and latest commit of a file */
function dates(file) {
  const log = execFileSync('git', ['log', '--follow', '--format=%cI', '--', file], { encoding: 'utf8' }).trim().split('\n')
  const now = new Date().toISOString()
  return { created: log.at(-1) || now, changed: log[0] || now }
}

function layout({ path, title, description, type = 'website', data, head = '', body, root = '../'.repeat(path.split('/').length - 1) }) {
  const nav = (slug) => `${root}docs/${slug}/`
  const meta = path === null ? '<meta name="robots" content="noindex">' : `<link rel="canonical" href="${site}${path}">
<meta property="og:url" content="${site}${path}">`
  const json = data ? `<script type="application/ld+json">${JSON.stringify(data).replaceAll('<', '\\u003c')}</script>` : ''
  return `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${escape(title)}</title>
<meta name="description" content="${escape(description)}">
${meta}
<meta name="theme-color" content="#0B1220">
<meta property="og:site_name" content="PlayoutForge">
<meta property="og:type" content="${type}">
<meta property="og:title" content="${escape(title)}">
<meta property="og:description" content="${escape(description)}">
<meta property="og:image" content="${site}media/share.jpg">
<meta property="og:image:width" content="1200">
<meta property="og:image:height" content="630">
<meta property="og:image:alt" content="PlayoutForge, run a TV channel from OBS Studio">
<meta name="twitter:card" content="summary_large_image">
<link rel="icon" href="${root}favicon.png" type="image/png">
${head}<style>
${css}</style>
${json}
</head>
<body>
<header><div class="wrap">
  <a class="name" href="${root || './'}"><img src="${root}favicon.png" width="36" height="36" alt="">PlayoutForge</a>
  <a class="optional" href="${root}#features">Features</a>
  <a href="${root}docs/">Docs</a>
  <a class="optional" href="${nav('24-7-stream')}">24/7 streams</a>
  <a class="gh" href="${repo}">GitHub</a>
  <a class="btn" href="${root}#install">Install</a>
</div></header>

<main class="wrap">
${body}
</main>

<footer><div class="wrap">
  <nav aria-label="Documentation"><strong>Documentation</strong>
    ${docs.map((d) => `<a href="${nav(d.slug)}">${d.label}</a>`).join('\n    ')}
  </nav>
  <nav aria-label="Project"><strong>Project</strong>
    <a href="${repo}">Source code</a>
    <a href="${repo}/releases">Releases</a>
    <a href="${repo}/issues/new/choose">Report a problem</a>
    <a href="${repo}/blob/main/docs/BUILDING.md">Build it yourself</a>
  </nav>
  <p>PlayoutForge ${version}. Free software under GPL-2.0-or-later. Made by <a href="${author.url}">${author.name}</a>.<br>An independent project, not affiliated with or endorsed by the OBS Project.</p>
</div></footer>
</body>
</html>
`
}

const demo = (path, label) => `<video class="demo" src="${path}.mp4" poster="${path}.webp" width="1120" height="${path.endsWith('manager') ? 612 : 630}" muted loop playsinline controls preload="none" aria-label="${escape(label)}"></video>`

const slugify = (text) => text.toLowerCase().replace(/[^\w\s-]/g, '').trim().replace(/\s+/g, '-')

const marked = new Marked({
  renderer: {
    heading({ tokens, depth, text }) {
      return `<h${depth} id="${slugify(text)}">${this.parser.parseInline(tokens)}</h${depth}>\n`
    },
    link({ href, tokens }) {
      const [file, hash] = href.split('#')
      const doc = docs.find((d) => d.file === file)
      if (doc) href = `../${doc.slug}/${hash ? `#${hash}` : ''}`
      else if (file && !/^https?:/.test(file)) href = new URL(file, `${repo}/blob/main/docs/`).href
      return `<a href="${href}">${this.parser.parseInline(tokens)}</a>`
    },
    image({ href, text }) {
      // The GIFs are for GitHub. The same demos are much smaller as video.
      return demo(`../../${href.replace(/\.gif$/, '')}`, text)
    },
    code({ text }) {
      return `<pre tabindex="0"><code>${escape(text)}</code></pre>\n`
    },
  },
  hooks: {
    // Wide tables scroll on their own instead of making the page wider.
    postprocess: (html) => html.replaceAll('<table>', '<div class="table" tabindex="0"><table>').replaceAll('</table>', '</table></div>'),
  },
})

function write(path, text) {
  mkdirSync(dirname(join(out, path)), { recursive: true })
  writeFileSync(join(out, path), text)
}

function breadcrumbs(...items) {
  return {
    '@type': 'BreadcrumbList',
    itemListElement: [['PlayoutForge', ''], ...items].map(([name, path], i) => (
      { '@type': 'ListItem', position: i + 1, name, item: site + path })),
  }
}

rmSync(out, { recursive: true, force: true })
mkdirSync(out)
cpSync('../docs/media', join(out, 'media'), { recursive: true })
// The README shows the GIFs. The website has videos.
for (const name of ['playout', 'manager', 'schedule']) rmSync(join(out, `media/${name}.gif`))
cpSync('favicon.png', join(out, 'favicon.png'))

const pages = []

const home = {
  path: '',
  title: 'PlayoutForge: playlist and schedule plugin for OBS Studio',
  description: 'Run a TV-style channel or 24/7 stream from OBS Studio. Free, open-source plugin with playlists, schedules and automatic stream restart.',
}
write('index.html', layout({
  ...home,
  head: '<link rel="preload" href="media/demo-poster.webp" as="image" type="image/webp" fetchpriority="high">\n',
  body: readFileSync('home.html', 'utf8'),
  data: {
    '@context': 'https://schema.org',
    '@graph': [
      {
        '@type': 'SoftwareApplication',
        '@id': `${site}#software`,
        name: 'PlayoutForge',
        url: site,
        description: home.description,
        applicationCategory: 'MultimediaApplication',
        operatingSystem: 'Windows 10, Windows 11',
        softwareVersion: version,
        softwareRequirements: 'OBS Studio',
        downloadUrl: `${repo}/releases`,
        license: 'https://www.gnu.org/licenses/old-licenses/gpl-2.0.html',
        image: `${site}media/share.jpg`,
        screenshot: `${site}media/demo-poster.jpg`,
        offers: { '@type': 'Offer', price: 0, priceCurrency: 'USD' },
        author,
        sameAs: repo,
      },
      {
        '@type': 'VideoObject',
        name: 'PlayoutForge demo: a TV-style channel in OBS Studio',
        description: 'Clips are trimmed and put in a playlist, played in OBS Studio, and started by a daily schedule.',
        thumbnailUrl: `${site}media/demo-poster.jpg`,
        uploadDate: dates('../docs/media/playoutforge-demo.mp4').created,
        duration: 'PT1M43S',
        contentUrl: `${site}media/playoutforge-demo.mp4`,
      },
    ],
  },
}))
pages.push({ path: '', changed: dates('home.html').changed })

for (const doc of docs) {
  const path = `docs/${doc.slug}/`
  const source = `../docs/${doc.file}`
  const { created, changed } = dates(source)
  const links = docs.map((d) => `<a href="../${d.slug}/"${d === doc ? ' aria-current="page"' : ''}>${d.label}</a>`)
  write(`${path}index.html`, layout({
    ...doc, path, type: 'article',
    body: `<div class="doc">
<nav class="side" aria-label="Docs"><a href="../">All docs</a>${links.join('')}</nav>
<article>
${marked.parse(readFileSync(source, 'utf8'))}<p class="edit"><a href="${repo}/edit/main/docs/${doc.file}">Suggest a change to this page</a></p>
</article>
</div>`,
    data: {
      '@context': 'https://schema.org',
      '@graph': [
        {
          '@type': 'TechArticle',
          headline: doc.title.split(' | ')[0],
          description: doc.description,
          url: site + path,
          image: `${site}media/share.jpg`,
          datePublished: created,
          dateModified: changed,
          author,
          about: { '@id': `${site}#software` },
        },
        breadcrumbs(['Docs', 'docs/'], [doc.label, path]),
      ],
    },
  }))
  pages.push({ path, changed })
}

write('docs/index.html', layout({
  path: 'docs/',
  title: 'Documentation and OBS Studio guides | PlayoutForge',
  description: 'Install PlayoutForge, build and schedule playlists in OBS Studio, and keep a 24/7 stream on air.',
  body: `<div class="doc-list">
<h1>Documentation</h1>
<ul>
${docs.map((d) => `<li><a href="${d.slug}/">${d.label}</a><p>${d.description}</p></li>`).join('\n')}
</ul>
</div>`,
  data: { '@context': 'https://schema.org', ...breadcrumbs(['Docs', 'docs/']) },
}))
pages.push({ path: 'docs/', changed: pages.map((p) => p.changed).sort((a, b) => new Date(a) - new Date(b)).at(-1) })

write('404.html', layout({
  // Served for any address, so relative links would break.
  path: null, root: '/PlayoutForge/',
  title: 'Page not found | PlayoutForge',
  description: 'This page does not exist.',
  body: `<div class="doc-list"><h1>Page not found</h1>
<p>The address may be mistyped, or the page has moved. Try the <a href="/PlayoutForge/docs/">documentation</a> or the <a href="/PlayoutForge/">front page</a>.</p></div>`,
}))

write('sitemap.xml', `<?xml version="1.0" encoding="UTF-8"?>
<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">
${pages.map((p) => `  <url><loc>${site}${p.path}</loc><lastmod>${p.changed}</lastmod></url>`).join('\n')}
</urlset>
`)

// Stop the deploy if a page links to something that isn't there.
const broken = []
for (const file of readdirSync(out, { recursive: true }).filter((f) => f.endsWith('.html'))) {
  const html = readFileSync(join(out, file), 'utf8')
  for (const [, link] of html.matchAll(/\s(?:href|src|poster)="([^"]+)"/g)) {
    const url = new URL(link, new URL(file.replaceAll('\\', '/').replace('index.html', ''), site))
    if (!url.href.startsWith(site)) continue
    let target = join(out, url.pathname.slice('/PlayoutForge/'.length))
    if (url.pathname.endsWith('/')) target = join(target, 'index.html')
    const ok = existsSync(target) && (!url.hash || readFileSync(target, 'utf8').includes(`id="${url.hash.slice(1)}"`))
    if (!ok) broken.push(`${file}: ${link}`)
  }
}
if (broken.length) {
  console.error(`Broken links:\n${broken.join('\n')}`)
  process.exit(1)
}
console.log(`Built ${pages.length} pages`)
