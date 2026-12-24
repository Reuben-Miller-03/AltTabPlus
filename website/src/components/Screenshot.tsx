import type {ReactNode} from 'react';
import useBaseUrl from '@docusaurus/useBaseUrl';
import ThemedImage from '@theme/ThemedImage';
import styles from './components.module.css';

// A framed screenshot. `src` is a path under website/static/img. With `dark`, that picture is
// shown instead when the site is in dark mode (settings pages have light/ and dark/ copies).
// Children, if any, are the caption. website/test/images.test.mjs checks both files exist.

type Props = {
  src: string;
  dark?: string;
  alt: string;
  children?: ReactNode;
};

export default function Screenshot({src, dark, alt, children}: Props): ReactNode {
  const light = useBaseUrl(`/img/${src}`);
  const darkUrl = useBaseUrl(`/img/${dark ?? src}`);
  return (
    <figure className={styles.screenshot}>
      <ThemedImage alt={alt} sources={{light, dark: darkUrl}} loading="lazy" />
      {children && <figcaption>{children}</figcaption>}
    </figure>
  );
}
