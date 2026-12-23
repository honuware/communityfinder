import { afterEach } from 'vitest';

// The unit tests' browser (jsdom) has no window size: it skips every sized
// @media rule. atScreenSize applies the ones that match a size, where they
// stand in their stylesheet, so getComputedStyle answers as it would there.
// It lays nothing out: read styles, not boxes. Not a .spec.ts, so vitest's
// afterEach is imported (as in guide-testing.ts).

let restore: Array<() => void> = [];

afterEach(() => {
  restore.forEach((undo) => undo());
  restore = [];
});

// Call it after rendering: a component's styles are added when it first renders.
export function atScreenSize(width: number, height: number): void {
  let applied = 0;
  for (const sheet of Array.from(document.styleSheets)) {
    for (const rule of Array.from(sheet.cssRules)) {
      const media = (rule as CSSMediaRule).media;
      if (!media || !matches(media.mediaText, width, height)) {
        continue;
      }
      const original = media.mediaText;
      media.mediaText = 'screen';
      restore.push(() => (media.mediaText = original));
      applied++;
    }
  }
  if (!applied) {
    throw new Error(`No @media rule applies at ${width}x${height}: is the component rendered?`);
  }
  // jsdom keeps computed styles until the document changes.
  document.head.appendChild(document.createElement('style')).remove();
}

// Only "(min|max-width|height: Npx)", with "and" and commas; anything else
// (hover, reduced motion) doesn't match.
function matches(query: string, width: number, height: number): boolean {
  return query.split(',').some((part) =>
    part.split(/\s+and\s+/).every((condition) => {
      const size = /^\(\s*(min|max)-(width|height)\s*:\s*([\d.]+)px\s*\)$/.exec(condition.trim());
      if (!size) {
        return false;
      }
      const actual = size[2] === 'width' ? width : height;
      return size[1] === 'min' ? actual >= Number(size[3]) : actual <= Number(size[3]);
    }),
  );
}

// A computed length in px. Fails on a length that isn't set in px.
export function px(element: Element | null, property: string): number {
  if (!element) {
    throw new Error(`Nothing to read ${property} from`);
  }
  const value = getComputedStyle(element).getPropertyValue(property);
  const length = /^(-?[\d.]+)(px)?$/.exec(value);
  if (!length || (!length[2] && Number(length[1]) !== 0)) {
    throw new Error(`${property} is "${value}", not a length in px`);
  }
  return Number(length[1]);
}
