import {themes as prismThemes} from 'prism-react-renderer';
import type {Config} from '@docusaurus/types';
import type * as Preset from '@docusaurus/preset-classic';

// The AltTab+ documentation site. Every page is written by hand in MDX: no build step writes,
// copies or rewrites a page.
//
// Runs in Node.js: no browser code here.

const repository = 'https://github.com/Reuben-Miller-03/AltTabPlus';

const config: Config = {
  title: 'AltTab+',
  tagline: 'A fast, customisable replacement for the Windows 11 Alt+Tab switcher.',
  favicon: 'img/logo.svg',

  future: {
    v4: true,
  },

  // GitHub Pages serves the gh-pages branch under the repository's
  // name. Moving the site means changing both of these together.
  url: 'https://reuben-miller-03.github.io',
  baseUrl: '/AltTabPlus/',
  trailingSlash: false,

  organizationName: 'Reuben-Miller-03',
  projectName: 'AltTabPlus',
  deploymentBranch: 'gh-pages',

  // A broken link or anchor fails the build, as DocFX's --warningsAsErrors did.
  onBrokenLinks: 'throw',
  onBrokenAnchors: 'throw',
  markdown: {
    format: 'mdx',
    hooks: {
      onBrokenMarkdownLinks: 'throw',
      onBrokenMarkdownImages: 'throw',
    },
  },

  i18n: {
    defaultLocale: 'en',
    locales: ['en'],
  },

  presets: [
    [
      'classic',
      {
        // The main docs: Documentation, Reference and Help, one sidebar each. This instance is
        // the one versioned at 1.0; until then only "current" exists.
        docs: {
          path: 'docs',
          routeBasePath: '/',
          sidebarPath: './sidebars.ts',
          editUrl: `${repository}/edit/master/website/`,
        },
        blog: false,
        theme: {
          customCss: './src/css/custom.css',
        },
      } satisfies Preset.Options,
    ],
  ],

  plugins: [
    // The changelog: its own docs instance so it's never versioned with the docs.
    [
      '@docusaurus/plugin-content-docs',
      {
        id: 'changelog',
        path: 'changelog',
        routeBasePath: 'changelog',
        sidebarPath: './sidebarsChangelog.ts',
        // Version numbers are the file names (0.11.0.mdx); don't read "0." as an ordering prefix.
        numberPrefixParser: false,
        editUrl: `${repository}/edit/master/website/`,
      },
    ],
  ],

  themes: [
    [
      '@easyops-cn/docusaurus-search-local',
      {
        hashed: true,
        language: ['en'],
        indexBlog: false,
        indexPages: true,
        docsDir: ['docs', 'changelog'],
        docsRouteBasePath: ['/', 'changelog'],
        explicitSearchResultPath: true,
        highlightSearchTermsOnTargetPage: true,
      },
    ],
  ],

  themeConfig: {
    colorMode: {
      respectPrefersColorScheme: true,
    },
    navbar: {
      title: 'AltTab+',
      logo: {
        alt: 'AltTab+',
        src: 'img/logo.svg',
      },
      items: [
        {type: 'docSidebar', sidebarId: 'documentation', position: 'left', label: 'Documentation'},
        {type: 'docSidebar', sidebarId: 'reference', position: 'left', label: 'Reference'},
        {type: 'docSidebar', sidebarId: 'help', position: 'left', label: 'Help'},
        {type: 'docSidebar', sidebarId: 'changelog', docsPluginId: 'changelog', position: 'left', label: 'Changelog'},
        {to: '/download', position: 'left', label: 'Download'},
        {href: repository, position: 'right', label: 'GitHub'},
      ],
    },
    footer: {
      style: 'light',
      links: [
        {
          title: 'Docs',
          items: [
            {label: 'Documentation', to: '/documentation'},
            {label: 'Reference', to: '/reference'},
            {label: 'Help', to: '/help'},
          ],
        },
        {
          title: 'Project',
          items: [
            {label: 'Download', to: '/download'},
            {label: 'Changelog', to: '/changelog'},
            {label: 'GitHub', href: repository},
          ],
        },
      ],
      copyright: 'AltTab+ documentation, built with Docusaurus from the AltTabPlus repository. MIT licence.',
    },
    prism: {
      theme: prismThemes.github,
      darkTheme: prismThemes.dracula,
      additionalLanguages: ['powershell', 'json', 'bash'],
    },
  } satisfies Preset.ThemeConfig,
};

export default config;
