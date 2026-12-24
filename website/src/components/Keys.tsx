import type {ReactNode} from 'react';
import styles from './components.module.css';

// One keyboard shortcut drawn as keys: <Keys combo="Ctrl+Alt+Tab" />. Key names are written as
// the page wants them shown (Alt, Tab, ←, Caps Lock); "+" on its own is the plus key ("Ctrl++").
// For a sequence, write one <Keys> per chord.

type Props = {
  combo: string;
};

// "Ctrl++" -> ["Ctrl", "+"]; "Alt+Tab" -> ["Alt", "Tab"].
export function splitChord(chord: string): string[] {
  const parts = chord.split('+');
  const keys: string[] = [];
  for (let i = 0; i < parts.length; i++) {
    if (parts[i] === '' && parts[i + 1] === '') {
      keys.push('+');
      i++;
    } else if (parts[i] !== '') {
      keys.push(parts[i]);
    }
  }
  return keys;
}

export default function Keys({combo}: Props): ReactNode {
  return (
    <span className={styles.keys}>
      {splitChord(combo.trim()).map((key, k) => (
        <span key={k}>
          {k > 0 && <span className={styles.plus}>+</span>}
          <kbd>{key}</kbd>
        </span>
      ))}
    </span>
  );
}
