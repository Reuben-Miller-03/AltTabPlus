import type {SidebarsConfig} from '@docusaurus/plugin-content-docs';

// The changelog's contents: the index, Unreleased, then every version, newest first. By hand: a
// release renames unreleased.mdx to its version, starts a new one and adds it here.

const sidebars: SidebarsConfig = {
  changelog: [
    {type: 'doc', id: 'index', label: 'All versions'},
    {type: 'doc', id: 'unreleased', label: 'Unreleased'},
    '0.12.0',
    '0.11.0',
    '0.10.0',
    '0.9.0',
    '0.8.0',
    '0.7.0',
    '0.6.0',
    {type: 'doc', id: '0.5.0-and-earlier', label: '0.5.0 and earlier'},
  ],
};

export default sidebars;
