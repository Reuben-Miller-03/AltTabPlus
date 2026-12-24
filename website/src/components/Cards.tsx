import type {ReactNode} from 'react';
import Link from '@docusaurus/Link';
import styles from './components.module.css';

// Link cards: <Cards><Card href="/documentation/use/search" title="Search">Text</Card></Cards>.
// `href` is a site route (checked by the build like any link) or a full URL.

export function Cards({children}: {children: ReactNode}): ReactNode {
  return <div className={styles.cards}>{children}</div>;
}

type CardProps = {
  href: string;
  title: string;
  children?: ReactNode;
};

export function Card({href, title, children}: CardProps): ReactNode {
  return (
    <Link className={styles.card} to={href}>
      <strong>{title}</strong>
      {children && <span>{children}</span>}
    </Link>
  );
}
