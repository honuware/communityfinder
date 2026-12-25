import { openGuide, text, texts, useGuideTestClock } from './guide-testing';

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
  // above its box: 8px between the boxes left 2px. Side by side, they're a clear
  // step apart too.
  it('keeps clear space between the Scene and Neighborhood filters', async () => {
    const { element } = await openGuide('/guide/venues');
    const filters = element.querySelector('.guide-page__filters');
    expect(texts(filters!, 'mat-label')).toEqual(['Scene', 'Neighborhood']);
    expect(getComputedStyle(filters!).flexWrap).toBe('wrap');
    // "<row>px <column>px": jsdom doesn't split the shorthand.
    const [row, column] = getComputedStyle(filters!).gap.split(' ').map(parseFloat);
    expect(row).toBeGreaterThanOrEqual(20);
    expect(column).toBeGreaterThanOrEqual(16);
  });

  it('puts the "include closed" choice in the address', async () => {
    const { element, settle, router } = await openGuide('/guide/venues?scene=bear');
    element.querySelector<HTMLInputElement>('.venue-directory__include-closed input')!.click();
    await settle();
    expect(router.url).toBe('/guide/venues?scene=bear&include_closed=true');
    expect(texts(element, '.entity-card__name')).toEqual(['The Lantern Room', 'The Wren']);
  });
});
