import type {ReactNode} from 'react';
import useBrokenLinks from '@docusaurus/useBrokenLinks';
import Keys from './Keys';
import styles from './components.module.css';

// The command reference. The props are the facts the DocsReference tests compare with the command
// registry and the built-in keymaps, so they must be plain string literals.
//
//   <Commands>
//   <Command id="switcher.open" name="Open switcher" scope="global" keys="Alt+Tab">Show the switcher.</Command>
//   <Command id="switcher.next" name="Next window" scope="open" keys="Tab, Backtick">Move forward.</Command>
//   </Commands>
//
// `scope` is "global" or "open" (while the switcher is open); `keys` lists the default chords,
// comma-separated, or is left out. Each row is an anchor: the id with dots as hyphens
// (#switcher-open). A keymap's changes use <Bindings> and <Binding keys="J" command="nav.down">.

export function commandAnchor(id: string): string {
  return id.replace(/\./g, '-');
}

function KeyList({keys}: {keys?: string}): ReactNode {
  const chords = (keys ?? '').split(',').map((chord) => chord.trim()).filter(Boolean);
  return chords.map((chord, i) => (
    <span key={chord}>
      {i > 0 && <br />}
      <Keys combo={chord} />
    </span>
  ));
}

export function Commands({children}: {children: ReactNode}): ReactNode {
  return (
    <table className={styles.commands}>
      <thead>
        <tr>
          <th>Command</th>
          <th>Id</th>
          <th>Scope</th>
          <th>Shortcut</th>
          <th>What it does</th>
        </tr>
      </thead>
      <tbody>{children}</tbody>
    </table>
  );
}

type CommandProps = {
  id: string;
  name: string;
  scope: 'global' | 'open';
  keys?: string;
  children?: ReactNode;
};

export function Command({id, name, scope, keys, children}: CommandProps): ReactNode {
  const anchor = commandAnchor(id);
  useBrokenLinks().collectAnchor(anchor);
  return (
    <tr id={anchor}>
      <td>{name}</td>
      <td>
        <code>{id}</code>
      </td>
      <td>{scope === 'global' ? 'Global' : 'While open'}</td>
      <td>
        <KeyList keys={keys} />
      </td>
      <td>{children}</td>
    </tr>
  );
}

export function Bindings({children}: {children: ReactNode}): ReactNode {
  return (
    <table>
      <thead>
        <tr>
          <th>Shortcut</th>
          <th>Command</th>
        </tr>
      </thead>
      <tbody>{children}</tbody>
    </table>
  );
}

type BindingProps = {
  keys: string;
  command: string;
  children?: ReactNode;
};

export function Binding({keys, command, children}: BindingProps): ReactNode {
  return (
    <tr>
      <td>
        <KeyList keys={keys} />
      </td>
      <td>
        {children} (<code>{command}</code>)
      </td>
    </tr>
  );
}
