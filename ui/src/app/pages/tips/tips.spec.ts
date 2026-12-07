import { DOCUMENT } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter } from '@angular/router';
import { AuthData, AuthService } from '@honuware/ui/auth';
import { BehaviorSubject, of } from 'rxjs';
import { vi } from 'vitest';
import { FEEDBACK_ACCESS, ReportRequest } from '../../core/feedback-access/feedback-access';
import { TipsPage } from './tips';

function render() {
  const authData: AuthData = { isAuth: false };
  const sendReport = vi.fn((request: ReportRequest, asMember: boolean) => {
    void request;
    void asMember;
    return of({ kept_with_account: false });
  });
  TestBed.configureTestingModule({
    imports: [TipsPage],
    providers: [
      provideNoopAnimations(),
      provideRouter([{ path: 'tips', component: TipsPage }]),
      {
        provide: FEEDBACK_ACCESS,
        useValue: {
          sendReport,
          getPolicy: () => of({ accepts_signed_out: true, message_max_length: 2000 }),
        },
      },
      { provide: AuthService, useValue: { authData, authData$: new BehaviorSubject(authData) } },
    ],
  });
  const fixture = TestBed.createComponent(TipsPage);
  fixture.detectChanges();
  return { fixture, element: fixture.nativeElement as HTMLElement, sendReport };
}

function text(element: Element | null | undefined): string {
  return element?.textContent?.replace(/\s+/g, ' ').trim() ?? '';
}

describe('TipsPage', () => {
  it('asks what we’re missing, and sends events to the submit form', () => {
    const { element } = render();
    expect(text(element.querySelector('h1'))).toBe("Tell us what we're missing");
    const events = element.querySelector('.tips__events')!;
    expect(text(events)).toBe(
      'Know of an event? Events go through the event submission form instead, so we can list its date and details.',
    );
    expect(events.querySelector('a')?.getAttribute('href')).toBe('/events/submit');
    expect(TestBed.inject(DOCUMENT).title).toBe("Tell us what we're missing · CommunityFinder");
  });

  it('holds the tip form: one message box, no kinds, nothing to cancel', () => {
    const { fixture, element, sendReport } = render();
    const form = element.querySelector('app-report-listing-form')!;
    expect(form.querySelector('mat-radio-button')).toBeNull();
    expect(form.querySelector('textarea')).not.toBeNull();
    expect(Array.from(form.querySelectorAll('button')).map(text)).toEqual(['Send']);

    const textarea = form.querySelector('textarea')!;
    textarea.value = 'A board-game night at the library in Kent.';
    textarea.dispatchEvent(new Event('input'));
    form.querySelector<HTMLButtonElement>('button[type="submit"]')!.click();
    fixture.detectChanges();
    expect(sendReport).toHaveBeenCalledWith(
      expect.objectContaining({ kind: 'tip', message: 'A board-game night at the library in Kent.' }),
      false,
    );
    expect(sendReport.mock.calls[0][0]).not.toHaveProperty('target_type');
  });
});
