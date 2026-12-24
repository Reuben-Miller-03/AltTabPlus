import type {ReactNode} from 'react';
import styles from './components.module.css';

// A grid of <Screenshot>s with captions (themes, layouts). Two or three across on a wide page,
// one on a phone.

export default function Gallery({children}: {children: ReactNode}): ReactNode {
  return <div className={styles.gallery}>{children}</div>;
}
