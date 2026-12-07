import { openGuide, text, texts, useGuideTestClock } from './guide-testing';

describe('ServicesPage', () => {
  useGuideTestClock();

  it('groups the services by kind, health first, everyday last', async () => {
    const { element } = await openGuide('/guide/services');
    expect(text(element.querySelector('h1'))).toBe('Services');
    expect(texts(element, '.services-page__group .guide-page__section-title')).toEqual([
      'STI testing',
      'PrEP',
      'Mental health',
      'Gender-affirming care',
      'Dental',
      'Everyday services',
    ]);
    const groups = element.querySelectorAll('.services-page__group');
    // Services link out, so each name carries the "opens elsewhere" icon.
    expect(texts(groups[0], '.entity-card__name')).toEqual([
      'Neighborhood Health Clinic open_in_new',
    ]);
    expect(texts(groups[5], '.entity-card__name')).toEqual(['Northside Barbers open_in_new']);
  });

  it('links each service out to its own site, with its phone number', async () => {
    const { element } = await openGuide('/guide/services');
    const clinic = element.querySelector('.services-page__group app-entity-card')!;
    const name = clinic.querySelector('.entity-card__name')!;
    expect(name.getAttribute('href')).toBe('https://example.org/neighborhood-health-clinic');
    expect(name.getAttribute('target')).toBe('_blank');
    expect(text(clinic.querySelector('.entity-card__phone'))).toBe('206-555-0601');
    expect(text(clinic.querySelector('.entity-card__meta'))).toBe('STI testing · Capitol Hill');
  });

  // CM1 §5.2, §5.4: services have no page of their own, so each card carries
  // "Tell us" and "Claim it" for its listing.
  it('offers a report and a claim on each card, naming its service', async () => {
    const { element } = await openGuide('/guide/services');
    const cards = Array.from(element.querySelectorAll('.services-page__group app-entity-card'));
    expect(cards.length).toBeGreaterThan(1);
    for (const card of cards) {
      expect(card.querySelector('app-report-listing')).not.toBeNull();
      expect(card.querySelector('app-claim-listing')).not.toBeNull();
    }
    expect(cards[0].querySelector('app-report-listing')?.getAttribute('data-target')).toBe(
      'service_listing:601',
    );
    expect(cards.at(-1)?.querySelector('app-claim-listing')?.getAttribute('data-target')).toBe(
      'service_listing:606',
    );
  });

  it('shows no report or claim on a venue card, which has its own page', async () => {
    const { element } = await openGuide('/guide/venues');
    expect(element.querySelector('app-entity-card')).not.toBeNull();
    expect(element.querySelector('app-entity-card app-report-listing')).toBeNull();
  });
});
