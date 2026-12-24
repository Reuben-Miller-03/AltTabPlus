import MDXComponents from '@theme-original/MDXComponents';
import {Card, Cards} from '@site/src/components/Cards';
import {Binding, Bindings, Command, Commands} from '@site/src/components/Command';
import Gallery from '@site/src/components/Gallery';
import Keys from '@site/src/components/Keys';
import Screenshot from '@site/src/components/Screenshot';
import {Choice, Setting} from '@site/src/components/Setting';

// The components every MDX page can use without importing them (plan, "Components"). Docusaurus's
// own (admonitions, <details>, code blocks) come from the original MDXComponents; <Tabs> and
// <TabItem> still need importing.
export default {
  ...MDXComponents,
  Binding,
  Bindings,
  Card,
  Cards,
  Choice,
  Command,
  Commands,
  Gallery,
  Keys,
  Screenshot,
  Setting,
};
