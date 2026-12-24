import type {ReactNode} from 'react';
import Link from '@docusaurus/Link';
import ThemedImage from '@theme/ThemedImage';
import useBaseUrl, {useBaseUrlUtils} from '@docusaurus/useBaseUrl';
import useDocusaurusContext from '@docusaurus/useDocusaurusContext';
import Layout from '@theme/Layout';
import Heading from '@theme/Heading';
import Keys from '@site/src/components/Keys';
import {Cards, Card} from '@site/src/components/Cards';
import styles from './index.module.css';

// The home page: what AltTab+ is, what it does, its layouts, why it's safe to run, and where to
// go next. Written by hand like every page; the pictures are the docs' own screenshots.

// Line icons in the style of Fluent's, 24 x 24, drawn with the text colour.
const icons: Record<string, ReactNode> = {
  fast: <path d="M13 2 4.5 13.5H11L10 22l8.5-11.5H12z" />,
  search: (
    <>
      <circle cx="10.5" cy="10.5" r="6.5" />
      <path d="m15.5 15.5 5 5" />
    </>
  ),
  actions: (
    <>
      <rect x="3" y="4" width="18" height="16" rx="2.5" />
      <path d="M3 8.5h18M14 13l4 4m0-4-4 4" />
    </>
  ),
  layouts: (
    <>
      <rect x="3" y="3" width="8" height="8" rx="2" />
      <rect x="13" y="3" width="8" height="8" rx="2" />
      <rect x="3" y="13" width="8" height="8" rx="2" />
      <rect x="13" y="13" width="8" height="8" rx="2" />
    </>
  ),
  keyboard: (
    <>
      <rect x="2" y="6" width="20" height="12" rx="2.5" />
      <path d="M6 10h.01M10 10h.01M14 10h.01M18 10h.01M7 14h10" />
    </>
  ),
  monitors: (
    <>
      <rect x="2" y="4" width="13" height="10" rx="1.5" />
      <rect x="11" y="8" width="11" height="9" rx="1.5" />
      <path d="M8.5 14v3M6 17.5h5M16.5 17v3M14 20.5h5" />
    </>
  ),
  rules: (
    <>
      <path d="M4 6h9M17 6h3M4 12h3M11 12h9M4 18h11M19 18h1" />
      <circle cx="15" cy="6" r="2" />
      <circle cx="9" cy="12" r="2" />
      <circle cx="17" cy="18" r="2" />
    </>
  ),
  tabs: (
    <>
      <path d="M3 19V8.5A1.5 1.5 0 0 1 4.5 7H9l1.5-2h4A1.5 1.5 0 0 1 16 6.5V7h3.5A1.5 1.5 0 0 1 21 8.5V19a1.5 1.5 0 0 1-1.5 1.5h-15A1.5 1.5 0 0 1 3 19z" />
      <path d="M3 11h18" />
    </>
  ),
  shield: (
    <>
      <path d="M12 3 4.5 6v5.5c0 4.6 3.1 8.2 7.5 9.5 4.4-1.3 7.5-4.9 7.5-9.5V6z" />
      <path d="m8.5 12 2.5 2.5 4.5-5" />
    </>
  ),
};

function Icon({name}: {name: keyof typeof icons}): ReactNode {
  return (
    <svg
      className={styles.icon}
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeWidth="1.6"
      strokeLinecap="round"
      strokeLinejoin="round"
      aria-hidden="true">
      {icons[name]}
    </svg>
  );
}

type Feature = {icon: keyof typeof icons; title: string; to: string; text: ReactNode};

const features: Feature[] = [
  {
    icon: 'fast',
    title: 'Switch like Windows, only faster',
    to: '/documentation/use',
    text: (
      <>
        A quick <Keys combo="Alt+Tab" /> switches without drawing anything; holding <Keys combo="Alt" /> shows the
        switcher within a frame or two.
      </>
    ),
  },
  {
    icon: 'search',
    title: 'Find windows by typing',
    to: '/documentation/use/search',
    text: 'Fuzzy search over titles, tabs and app names, filters for monitors, desktops and apps, and hint keys for switching without the arrows.',
  },
  {
    icon: 'actions',
    title: 'Act on windows',
    to: '/documentation/use/window-actions',
    text: 'Close, minimise, snap, move to another monitor, keep on top, pin or end a hung app, without switching to it first.',
  },
  {
    icon: 'layouts',
    title: 'Seven layouts, eight themes',
    to: '/documentation/customize',
    text: 'From a plain search list to a wall of live previews, or design your own card in the card designer.',
  },
  {
    icon: 'keyboard',
    title: 'Every shortcut is yours',
    to: '/reference/shortcuts',
    text: 'Rebind anything, Alt+Tab included, start from Vim or Emacs keys, and add shortcuts that bring up an app.',
  },
  {
    icon: 'monitors',
    title: 'Monitors and desktops',
    to: '/documentation/use/monitors-desktops',
    text: "Open on the monitor you're working on, list only its windows, or show a switcher on every monitor.",
  },
  {
    icon: 'rules',
    title: 'Rules and profiles',
    to: '/documentation/customize/rules',
    text: "Hide, pin, rename or group apps, let games keep Windows' Alt+Tab, and change whole sets of settings automatically.",
  },
  {
    icon: 'tabs',
    title: 'Browser and Explorer tabs',
    to: '/documentation/use/tabs',
    text: "File Explorer's tabs and your browser's appear beside their windows, so one search finds either.",
  },
];

const layouts: {src: string; name: string}[] = [
  {src: 'layouts/grid.png', name: 'Grid'},
  {src: 'layouts/search-list.png', name: 'Search List'},
  {src: 'layouts/preview-wall.png', name: 'Preview Wall'},
  {src: 'layouts/filmstrip.png', name: 'Filmstrip'},
  {src: 'layouts/cover-flow.png', name: 'Cover Flow'},
  {src: 'layouts/stack.png', name: '3D Stack'},
  {src: 'layouts/compact.png', name: 'Compact'},
  {src: 'layouts/canvas.png', name: 'Canvas'},
];

const safety: {title: string; text: string}[] = [
  {
    title: 'Alt+Tab always comes back',
    text: 'Pause, quit, crash or uninstall: the keyboard hook is removed on every way out, so Windows’ own switcher takes over.',
  },
  {
    title: 'Nothing running while idle',
    text: 'No polling. With the switcher closed it waits for Windows to say something changed, and gives memory back when unused.',
  },
  {
    title: 'Nothing about you is sent',
    text: 'No telemetry. The only things that go online are the update check and the gallery, and both can be turned off.',
  },
  {
    title: 'Easy to leave',
    text: 'A portable build that keeps everything beside it, safe mode after repeated crashes, and an uninstall that cleans up.',
  },
];

function Hero(): ReactNode {
  const {siteConfig} = useDocusaurusContext();
  return (
    <header className={styles.hero}>
      <div className="container">
        <p className={styles.eyebrow}>For Windows 11</p>
        <Heading as="h1" className={styles.title}>
          Alt+Tab, but yours.
        </Heading>
        <p className={styles.lead}>{siteConfig.tagline} Search by typing, act on windows without switching to them, live previews, every monitor and desktop, and a look you can change down to every card.</p>
        <div className={styles.actions}>
          <Link className="button button--primary button--lg" to="/download">
            Download
          </Link>
          <Link className="button button--secondary button--lg" to="/documentation/get-started">
            Get started
          </Link>
        </div>
        <div className={styles.desktop}>
          <ThemedImage
            className={styles.shot}
            alt="The AltTab+ switcher in the Grid layout, showing five windows with live previews"
            sources={{
              light: useBaseUrl('/img/themes/windows-default-light.png'),
              dark: useBaseUrl('/img/themes/windows-default-dark.png'),
            }}
          />
        </div>
      </div>
    </header>
  );
}

function Features(): ReactNode {
  return (
    <section className={styles.section}>
      <div className="container">
        <Heading as="h2" className={styles.sectionTitle}>
          What it does
        </Heading>
        <div className={styles.features}>
          {features.map((f) => (
            <Link key={f.title} to={f.to} className={styles.feature}>
              <Icon name={f.icon} />
              <strong>{f.title}</strong>
              <span>{f.text}</span>
            </Link>
          ))}
        </div>
      </div>
    </section>
  );
}

function Layouts(): ReactNode {
  const {withBaseUrl} = useBaseUrlUtils();
  return (
    <section className={styles.section}>
      <div className="container">
        <Heading as="h2" className={styles.sectionTitle}>
          A layout for the way you work
        </Heading>
        <p className={styles.sectionLead}>
          Ten built-in layouts and eight themes, each following Windows’ light or dark mode. Change any of them,
          or <Link to="/documentation/settings/customise#card">design your own card</Link>.
        </p>
        <div className={styles.layouts}>
          {layouts.map((l) => (
            <Link key={l.src} to="/documentation/customize/layouts" className={styles.layout}>
              <img src={withBaseUrl('/img/' + l.src)} alt={`The ${l.name} layout`} loading="lazy" />
              <span>{l.name}</span>
            </Link>
          ))}
        </div>
      </div>
    </section>
  );
}

function Safety(): ReactNode {
  return (
    <section className={styles.section}>
      <div className={`container ${styles.safety}`}>
        <div>
          <Icon name="shield" />
          <Heading as="h2" className={styles.sectionTitle}>
            Careful with your PC
          </Heading>
          <p className={styles.sectionLead}>
            A switcher sits between you and every window, so it has to be dependable. AltTab+ is built never to leave
            you without Alt+Tab.
          </p>
          <Link to="/help/privacy">What AltTab+ keeps, and what goes online</Link>
        </div>
        <ul className={styles.safetyList}>
          {safety.map((s) => (
            <li key={s.title}>
              <strong>{s.title}</strong>
              <span>{s.text}</span>
            </li>
          ))}
        </ul>
      </div>
    </section>
  );
}

function Next(): ReactNode {
  return (
    <section className={styles.section}>
      <div className="container">
        <Heading as="h2" className={styles.sectionTitle}>
          Read the docs
        </Heading>
        <Cards>
          <Card href="/documentation/get-started/install" title="Install">
            Download, unzip, run. What you need and where things go.
          </Card>
          <Card href="/documentation/use" title="Switch windows">
            The keys, sticky mode, the current app’s windows and the mouse.
          </Card>
          <Card href="/documentation/settings" title="Settings">
            Every page of the settings window, with every option explained.
          </Card>
          <Card href="/documentation/customize" title="Make it yours">
            Themes, layouts, the designer, per-app rules, profiles and packages.
          </Card>
          <Card href="/reference" title="Reference">
            Every setting, command, shortcut and file format, and scripting.
          </Card>
          <Card href="/help" title="Help">
            Getting Alt+Tab back, safe mode, diagnostics and the FAQ.
          </Card>
        </Cards>
      </div>
    </section>
  );
}

export default function Home(): ReactNode {
  const {siteConfig} = useDocusaurusContext();
  return (
    <Layout title="Alt+Tab, but yours" description={siteConfig.tagline}>
      <Hero />
      <main>
        <Features />
        <Layouts />
        <Safety />
        <Next />
        <section className={styles.cta}>
          <div className="container">
            <Heading as="h2">Try it in a minute</Heading>
            <p>Unzip and run. Quitting gives Alt+Tab straight back to Windows.</p>
            <Link className="button button--primary button--lg" to="/download">
              Download AltTab+
            </Link>
          </div>
        </section>
      </main>
    </Layout>
  );
}
