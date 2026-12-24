import {Children, isValidElement, type ReactElement, type ReactNode} from 'react';
import Heading from '@theme/Heading';
import styles from './components.module.css';

// One setting from settings.json, as the settings reference and the guide's settings pages show
// it. The props are the facts the DocsReference tests compare with the settings registry, so they
// must be plain string literals (or the bare word `more`):
//
//   <Setting id="switcher.sort" name="Order of the list" type="Choice" default="recent">
//   How windows are ordered before you type.
//
//   <Choice value="recent">Most recently used</Choice>
//   <Choice value="app">By app</Choice>
//   </Setting>
//
// `id` is the dotted key; its anchor is the key with dots as hyphens (#switcher-sort). `default`
// is the value as JSON (`100`, `true`, `"system"`, `[]`), except for a Choice setting, where it's
// the value's name (`recent`). `more` marks a setting under the page's More options expander,
// `inside` names the setting whose card it's shown in, and `restart` marks one that applies only
// after AltTab+ restarts. Children are the description, in prose, plus a <Choice> per value of a
// Choice setting.

type ChoiceProps = {
  value: string;
  children: ReactNode;
};

export function Choice({children}: ChoiceProps): ReactNode {
  return <>{children}</>;
}
Choice.isChoice = true;

type SettingProps = {
  id: string;
  name: string;
  type: string;
  default: string;
  range?: string;
  more?: boolean;
  inside?: string;
  restart?: boolean;
  children?: ReactNode;
};

function isChoice(node: ReactNode): node is ReactElement<ChoiceProps> {
  return isValidElement(node) && (node.type as {isChoice?: boolean}).isChoice === true;
}

export function settingAnchor(id: string): string {
  return id.replace(/\./g, '-');
}

export function Setting({
  id,
  name,
  type,
  default: defaultValue,
  range,
  more,
  inside,
  restart,
  children,
}: SettingProps): ReactNode {
  const all = Children.toArray(children);
  const choices = all.filter(isChoice);
  const description = all.filter((child) => !isChoice(child));
  const defaultLabel = choices.find((choice) => choice.props.value === defaultValue)?.props.children;
  return (
    <div className={styles.setting}>
      <Heading as="h4" id={settingAnchor(id)}>
        {name}
        {more && <span className={styles.badge}>More options</span>}
      </Heading>
      {description}
      <table className={styles.facts}>
        <tbody>
          <tr>
            <th>Key</th>
            <td>
              <code>{id}</code>
            </td>
          </tr>
          <tr>
            <th>Type</th>
            <td>{type}</td>
          </tr>
          <tr>
            <th>Default</th>
            <td>
              <code>{defaultValue}</code>
              {defaultLabel && <> ({defaultLabel})</>}
            </td>
          </tr>
          {range && (
            <tr>
              <th>Range</th>
              <td>{range}</td>
            </tr>
          )}
          {inside && (
            <tr>
              <th>Where</th>
              <td>
                Open <strong>{inside}</strong> to see it
              </td>
            </tr>
          )}
          {restart && (
            <tr>
              <th>Applies</th>
              <td>After AltTab+ restarts</td>
            </tr>
          )}
          {choices.length > 0 && (
            <tr>
              <th>Choices</th>
              <td>
                <ul className={styles.choices}>
                  {choices.map((choice) => (
                    <li key={choice.props.value}>
                      <code>{choice.props.value}</code>: {choice.props.children}
                    </li>
                  ))}
                </ul>
              </td>
            </tr>
          )}
        </tbody>
      </table>
    </div>
  );
}
