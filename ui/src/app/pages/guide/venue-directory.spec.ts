import { openGuide, text, texts, useGuideTestClock } from './guide-testing';

// The space between a flex row's rows, then between its columns, in px.
// jsdom doesn't split the shorthand: "<row>px <column>px".
function gaps(row: Element): number[] {
  return getComputedStyle(row).gap.split(' ').map(parseFloat);
}

describe('VenueDirectoryPage', () => {
  useGuideTestClock();

  it('lists the open venues by name, with their neighborhoods', async () => {
    const { element } = await openGuide('/guide/venues');
    expect(text(element.querySelector('h1'))).toBe('Venues');
    expect(texts(element, '.entity-card__name')).toEqual([
      'Columbia City Social Club',
      'Driftwood Hall',
      'Eastside Commons',
      'Iron & Oak',
      'The Lantern Room',
    ]);
    expect(texts(element, '.entity-card__meta')).toEqual([
      'Columbia City',
      'Ballard',
      'Bellevue',
      'Capitol Hill',
      'Capitol Hill',
    ]);
  });

  it('filters by what the address says, and can bring closed venues back', async () => {
    const bears = await openGuide('/guide/venues?scene=bear');
    expect(texts(bears.element, '.entity-card__name')).toEqual(['The Lantern Room']);

    await bears.harness.navigateByUrl('/guide/venues?scene=bear&include_closed=true');
    expect(texts(bears.element, '.entity-card__name')).toEqual(['The Lantern Room', 'The Wren']);
    expect(texts(bears.element, '.entity-card__badge')).toEqual(['Closed']);

    await bears.harness.navigateByUrl('/guide/venues?scene=furry');
    expect(text(bears.element.querySelector('.guide-page__empty'))).toContain(
      'No venues match these filters.',
    );
  });

  // On a phone Neighborhood stacks under Scene, and its floating label rises 6px
  // above its box: 8px between the boxes left 2px.
  it('keeps clear space between the Scene and Neighborhood filters', async () => {
    const { element } = await openGuide('/guide/venues');
    const filters = element.querySelector('.guide-page__filters');
    expect(texts(filters!, 'mat-label')).toEqual(['Scene', 'Neighborhood']);
    expect(getComputedStyle(filters!).flexWrap).toBe('wrap');
    const [row, column] = gaps(filters!);
    expect(row).toBeGreaterThanOrEqual(20);
    expect(column).toBeGreaterThanOrEqual(12);
  });

  // Choosing a filter adds "Clear filters" to the row. In Chrome at the page's
  // full 760px, the row's four controls fit with 12px between them, with 1px to
  // spare: at 16px the button wrapped, and the list jumped down 60px.
  it('leaves room on the row for "Clear filters" when a filter is chosen', async () => {
    const { element } = await openGuide('/guide/venues?scene=bear');
    const filters = element.querySelector('.guide-page__filters')!;
    expect(filters.children.length).toBe(4);
    expect(text(filters.lastElementChild)).toBe('Clear filters');
    expect(gaps(filters)[1]).toBeLessThanOrEqual(12);
  });

  it('puts the "include closed" choice in the address', async () => {
    const { element, settle, router } = await openGuide('/guide/venues?scene=bear');
    element.querySelector<HTMLInputElement>('.venue-directory__include-closed input')!.click();
    await settle();
    expect(router.url).toBe('/guide/venues?scene=bear&include_closed=true');
    expect(texts(element, '.entity-card__name')).toEqual(['The Lantern Room', 'The Wren']);
  });
});
