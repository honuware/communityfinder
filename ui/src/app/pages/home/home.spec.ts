import { ComponentFixture, TestBed } from '@angular/core/testing';
import { provideRouter } from '@angular/router';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { of } from 'rxjs';
import { COMMUNITY_ACCESS, CommunityAccess } from '../../core/community-access/community-access';
import { normalizeEvent } from '../../core/types/events.types';
import { atScreenSize, px } from '../../core/testing/screen-size';
import { Home } from './home';

// Only what Home's upcoming-events strip calls.
const mockAccess: Partial<CommunityAccess> = {
  getSiteInfo: () => of({ display_name: 'CommunityFinder', website_url: '', logo_url: '' }),
  getUpcomingEvents: () =>
    of({
      items: [
        normalizeEvent({ id: 7, title: 'Karaoke Night', starts_at_us: 1_786_000_000_000_000 }),
      ],
      from_us: 0,
      to_us: 0,
      adult_hidden: true,
    }),
};

describe('Home', () => {
  let fixture: ComponentFixture<Home>;

  beforeEach(async () => {
    await TestBed.configureTestingModule({
      imports: [Home],
      providers: [
        provideRouter([]),
        provideNoopAnimations(),
        { provide: COMMUNITY_ACCESS, useValue: mockAccess },
      ],
    }).compileComponents();
    fixture = TestBed.createComponent(Home);
    fixture.detectChanges();
  });

  it('creates', () => {
    expect(fixture.componentInstance).toBeTruthy();
  });

  it('welcomes visitors by the community name, with no server status', () => {
    const text = fixture.nativeElement.textContent as string;
    expect(text).toContain('Welcome to CommunityFinder');
    expect(text).not.toMatch(/server|health|unknown/i);
  });

  // DR26: at 360px the page is 328px wide inside its margins. The widest label
  // of each column ("Organizations", 105px, and "weekend", 70px) has to fit
  // beside the tiles' own spacing, or the right-hand tiles pass the hero's edge.
  it('leaves the quick links room for their labels at 360px', () => {
    atScreenSize(360, 780);
    const element = fixture.nativeElement as HTMLElement;
    const link = element.querySelector('.home-quick__link');
    const icon = element.querySelector('.home-quick__icon');
    const spacing =
      px(link, 'padding-left') +
      px(link, 'padding-right') +
      2 + // borders
      px(link, 'gap') +
      px(icon, 'padding-left') +
      px(icon, 'padding-right') +
      24; // the icon
    expect(spacing).toBeGreaterThan(26);
    const gridGap = px(element.querySelector('.home-quick'), 'gap');
    expect(328 - gridGap - 2 * spacing).toBeGreaterThanOrEqual(105 + 70);
  });

  it('hosts the upcoming-events strip (EV2 §3.9)', () => {
    const strip = (fixture.nativeElement as HTMLElement).querySelector('app-upcoming-events-strip');
    expect(strip?.textContent).toContain('Karaoke Night');
  });
});
