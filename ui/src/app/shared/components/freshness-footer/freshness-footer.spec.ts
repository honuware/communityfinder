import { TestBed } from '@angular/core/testing';
import { TargetType } from '../../../core/feedback-access/feedback-access';
import { FreshnessStatus } from '../../../core/types/events.types';
import { pacificWallClockToUs } from '../../../core/utils/events-date.utils';
import { FreshnessFooter } from './freshness-footer';

function render(status: FreshnessStatus, lastVerifiedAtUs: number | null, closedLabel?: string) {
  const fixture = TestBed.createComponent(FreshnessFooter);
  fixture.componentRef.setInput('status', status);
  fixture.componentRef.setInput('lastVerifiedAtUs', lastVerifiedAtUs);
  if (closedLabel) {
    fixture.componentRef.setInput('closedLabel', closedLabel);
  }
  fixture.detectChanges();
  const element = fixture.nativeElement as HTMLElement;
  return {
    marker: element.querySelector('.freshness-footer__marker')?.textContent?.trim() ?? '',
    text: element.textContent?.replace(/\s+/g, ' ').trim() ?? '',
  };
}

describe('FreshnessFooter', () => {
  // New Year's Eve, 8 PM Seattle time: already January in UTC.
  const NEW_YEARS_EVE = pacificWallClockToUs(2026, 12, 31, 20);

  it('dates the last check in Seattle time, and shows no marker when open', () => {
    expect(render('open', NEW_YEARS_EVE)).toEqual({ marker: '', text: 'Verified December 2026' });
    expect(render('unverified', null)).toEqual({ marker: '', text: 'Not yet verified' });
  });

  it('marks a listing that is not simply open', () => {
    expect(render('closed', NEW_YEARS_EVE).marker).toBe('Closed');
    expect(render('closed', NEW_YEARS_EVE, 'Ended').marker).toBe('Ended');
    expect(render('moved', null).marker).toBe('Moved');
    expect(render('seasonal', null).text).toBe('Seasonal Not yet verified');
  });

  // CM1 §5.2, §5.4.
  describe('with what the page is of', () => {
    // The links need nothing until one is opened, so the footer needs no more
    // providers than before.
    function renderFor(targetType: TargetType | null, targetId: number | null, pageTitle: string) {
      const fixture = TestBed.createComponent(FreshnessFooter);
      fixture.componentRef.setInput('status', 'open');
      fixture.componentRef.setInput('targetType', targetType);
      fixture.componentRef.setInput('targetId', targetId);
      fixture.componentRef.setInput('pageTitle', pageTitle);
      fixture.detectChanges();
      const element = fixture.nativeElement as HTMLElement;
      return {
        report: element.querySelector('app-report-listing')?.getAttribute('data-target') ?? null,
        claim: element.querySelector('app-claim-listing')?.getAttribute('data-target') ?? null,
        links: Array.from(element.querySelectorAll('button')).map((button) => button.textContent?.trim()),
      };
    }

    it('offers "Tell us" and, for a listing someone can own, "Claim it"', () => {
      expect(renderFor('venue', 4, 'The Cuff')).toEqual({
        report: 'venue:4',
        claim: 'venue:4',
        links: ['Something wrong or out of date? Tell us', 'Is this yours? Claim it'],
      });
      expect(renderFor('series', 11, 'Bear Happy Hour').claim).toBe('series:11');
      expect(renderFor('organization', 2, 'Rain City League').claim).toBe('organization:2');
    });

    it('offers only "Tell us" for a place or a guide page', () => {
      expect(renderFor('place', 5, 'The Mural')).toEqual({
        report: 'place:5',
        claim: null,
        links: ['Something wrong or out of date? Tell us'],
      });
      expect(renderFor('guide_page', 701, 'Leather & kink').claim).toBeNull();
    });

    it('offers neither without a whole target', () => {
      expect(renderFor(null, null, '')).toEqual({ report: null, claim: null, links: [] });
      expect(renderFor('venue', null, 'The Cuff').report).toBeNull();
      expect(renderFor('venue', 4, '').report).toBeNull();
    });
  });
});
