import { HttpErrorResponse } from '@angular/common/http';
import { TestBed } from '@angular/core/testing';
import { By } from '@angular/platform-browser';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter, Router } from '@angular/router';
import { AuthData, AuthService } from '@honuware/ui/auth';
import { SimpleDateComponent } from '@honuware/ui/controls';
import { BehaviorSubject, Observable, of, throwError } from 'rxjs';
import { vi } from 'vitest';
import {
  FEEDBACK_ACCESS,
  ReportPolicy,
  ReportRequest,
  SentReport,
  TargetType,
} from '../../../core/feedback-access/feedback-access';
import { SiteConfigService } from '../../../core/services/site-config.service';
import { pacificWallClockToUs } from '../../../core/utils/events-date.utils';
import { ReportListingForm } from './report-listing-form';

const SIGNED_OUT: AuthData = { isAuth: false };
const MEMBER: AuthData = {
  isAuth: true,
  personId: 7,
  firstName: 'Pat',
  lastName: 'Member',
  email: 'pat@example.com',
  createdAt: '',
  isAdmin: false,
  roles: [],
  permissions: [],
  mustChangePassword: false,
};

interface RenderOptions {
  authData?: AuthData;
  policy?: ReportPolicy;
  reply?: () => Observable<SentReport>;
  // null: the tip form.
  target?: { type: TargetType; id: number } | null;
}

function render(options: RenderOptions = {}) {
  // By default, as the server answers anything but a health listing.
  const sendReport = vi.fn((request: ReportRequest, asMember: boolean) => {
    void request;
    return (options.reply ?? (() => of({ kept_with_account: asMember })))();
  });
  const getPolicy = vi.fn(() => of(options.policy ?? { accepts_signed_out: true, message_max_length: 2000 }));
  const authData = options.authData ?? SIGNED_OUT;
  TestBed.configureTestingModule({
    imports: [ReportListingForm],
    providers: [
      provideNoopAnimations(),
      provideRouter([]),
      { provide: FEEDBACK_ACCESS, useValue: { sendReport, getPolicy } },
      { provide: AuthService, useValue: { authData, authData$: new BehaviorSubject(authData) } },
    ],
  });
  // Where the visitor is: the path is all that's sent.
  vi.spyOn(TestBed.inject(Router), 'url', 'get').mockReturnValue('/guide/venues/the-cuff?from=list#top');
  const fixture = TestBed.createComponent(ReportListingForm);
  const target = options.target === undefined ? { type: 'venue' as TargetType, id: 4 } : options.target;
  if (target) {
    fixture.componentRef.setInput('targetType', target.type);
    fixture.componentRef.setInput('targetId', target.id);
  } else {
    fixture.componentRef.setInput('cancellable', false);
  }
  fixture.componentRef.setInput('pageTitle', target ? 'The Cuff' : 'Tips');
  const closed = vi.fn();
  fixture.componentInstance.closed.subscribe(closed);
  fixture.detectChanges();
  const element = fixture.nativeElement as HTMLElement;
  const send = () => {
    element.querySelector<HTMLButtonElement>('button[type="submit"]')!.click();
    fixture.detectChanges();
  };
  const setKind = (kind: string) => {
    fixture.componentInstance.form.controls.kind.setValue(kind as never);
    fixture.detectChanges();
  };
  return { fixture, form: fixture.componentInstance, element, sendReport, closed, send, setKind };
}

function text(element: Element | null | undefined): string {
  return element?.textContent?.replace(/\s+/g, ' ').trim() ?? '';
}

function button(within: Element, label: string): HTMLButtonElement {
  return Array.from(within.querySelectorAll('button')).find((entry) => text(entry) === label)!;
}

function problem(status: number, body: Record<string, unknown>) {
  return () => throwError(() => new HttpErrorResponse({ status, error: body }));
}

describe('ReportListingForm', () => {
  afterEach(() => vi.restoreAllMocks());

  it('offers the four kinds, and sends the target, the page and what was typed', () => {
    const { form, element, sendReport, send, setKind } = render();
    expect(text(element.querySelector('h3'))).toBe('Something wrong with The Cuff?');
    expect(Array.from(element.querySelectorAll('mat-radio-button')).map(text)).toEqual([
      "It's closed",
      'It moved',
      'Something here is wrong or out of date',
      "There's something new",
    ]);
    setKind('out_of_date');
    form.form.controls.message.setValue('  The hours changed.  ');
    form.form.controls.replyEmail.setValue(' me@example.com ');
    send();
    expect(sendReport).toHaveBeenCalledWith(
      {
        kind: 'out_of_date',
        target_type: 'venue',
        target_id: 4,
        page_path: '/guide/venues/the-cuff',
        page_title: 'The Cuff',
        message: 'The hours changed.',
        reply_email: 'me@example.com',
        website: '',
      },
      false,
    );
    expect(text(element.querySelector('[role="status"]'))).toBe("Thanks. We'll check it.");
    expect(element.querySelector('form')).toBeNull();
  });

  it('asks "Since when?" only for closed and moved, and sends the day', () => {
    const { fixture, form, element, sendReport, send, setKind } = render();
    for (const kind of ['out_of_date', 'new_info']) {
      setKind(kind);
      expect(fixture.debugElement.query(By.directive(SimpleDateComponent))).toBeNull();
    }
    setKind('moved');
    const picker = fixture.debugElement.query(By.directive(SimpleDateComponent));
    expect(picker).not.toBeNull();
    expect(form.datePickerField().label).toBe('Moving');
    setKind('closed');
    expect(form.datePickerField().label).toBe('Closing');
    expect(text(element.querySelector('.report-form__date'))).toContain('Since when? (optional)');

    form.form.controls.sinceDate.setValue('2026-11-30');
    form.form.controls.message.setValue('Shut for good.');
    send();
    expect(sendReport.mock.calls[0][0]).toMatchObject({
      kind: 'closed',
      effective_date_us: pacificWallClockToUs(2026, 11, 30, 12),
    });
  });

  it('drops a date left over from closed when the kind changes', () => {
    const { form, sendReport, send, setKind } = render();
    setKind('closed');
    form.form.controls.sinceDate.setValue('2026-11-30');
    setKind('new_info');
    form.form.controls.message.setValue('A new night on Thursdays.');
    send();
    expect(sendReport.mock.calls[0][0].effective_date_us).toBeUndefined();
  });

  it('checks the server’s rules first, with its words', () => {
    const { form, element, sendReport, send, setKind } = render({
      policy: { accepts_signed_out: true, message_max_length: 10 },
    });
    send();
    expect(text(element.querySelector('[data-field="kind"]'))).toBe('Tell us what kind of change it is.');
    setKind('closed');
    send();
    expect(text(element.querySelector('[data-field="message"]'))).toBe('Tell us what you noticed.');
    form.form.controls.message.setValue('More than ten characters.');
    send();
    expect(text(element.querySelector('[data-field="message"]'))).toBe(
      'Please keep your message under 10 characters.',
    );
    form.form.controls.message.setValue('Gone.');
    form.form.controls.replyEmail.setValue('not an address');
    send();
    expect(text(element.querySelector('[data-field="reply_email"]'))).toBe(
      "That doesn't look like an email address.",
    );
    expect(sendReport).not.toHaveBeenCalled();
  });

  // Found in the 12/5 live walkthrough: an event is one date, so it's
  // cancelled, not "closed since".
  it('about an event, says "It\'s cancelled" and asks no "Since when?"', () => {
    const { form, element, sendReport, send, setKind } = render({ target: { type: 'event', id: 23 } });
    expect(Array.from(element.querySelectorAll('mat-radio-button')).map(text)).toEqual([
      "It's cancelled",
      'It moved',
      'Something here is wrong or out of date',
      "There's something new",
    ]);
    setKind('closed');
    expect(element.querySelector('hw-simple-date')).toBeNull();
    form.form.controls.message.setValue('Off this week.');
    send();
    expect(sendReport.mock.calls[0][0]).toMatchObject({ kind: 'closed', target_type: 'event', target_id: 23 });
    expect(sendReport.mock.calls[0][0].effective_date_us).toBeUndefined();
  });

  // Found in the 12/5 live walkthrough: the error stayed after it was fixed.
  it('drops an error once they change the form', () => {
    const { element, send, setKind } = render();
    send();
    expect(text(element.querySelector('[data-field="kind"]'))).toBe('Tell us what kind of change it is.');
    setKind('closed');
    expect(element.querySelector('[data-field="kind"]')).toBeNull();
  });

  it('shows a refusal about a field by that field, keeping what was typed', () => {
    const { form, element, send, setKind } = render({
      reply: problem(400, {
        error_code: 'BAD_DATE',
        field: 'effective_date_us',
        detail: 'A date only goes with "It\'s closed" or "It moved".',
      }),
    });
    setKind('moved');
    form.form.controls.message.setValue('Pike Street now.');
    send();
    expect(text(element.querySelector('[data-field="effective_date_us"]'))).toBe(
      'A date only goes with "It\'s closed" or "It moved".',
    );
    expect(form.form.controls.message.value).toBe('Pike Street now.');
  });

  it('offers the contact address, with the report written out, when it can’t be sent', () => {
    const { fixture, form, element, send, setKind } = render({
      reply: problem(503, { detail: 'x' }),
    });
    setKind('closed');
    form.form.controls.sinceDate.setValue('2026-11-30');
    form.form.controls.message.setValue('Shut for good.');
    send();
    const alert = element.querySelector('[role="alert"]')!;
    const contact = TestBed.inject(SiteConfigService).config.contactEmail;
    expect(text(alert)).toBe(`We couldn't send this just now. Please email us at ${contact} instead.`);
    const mailto = new URL(alert.querySelector('a')!.getAttribute('href')!);
    expect(mailto.pathname).toBe(contact);
    expect(mailto.searchParams.get('subject')).toBe('Report: The Cuff');
    const body = mailto.searchParams.get('body')!;
    expect(body).toContain('/guide/venues/the-cuff');
    expect(body).toContain("What's changed: It's closed");
    expect(body).toContain('Since: 2026-11-30');
    expect(body).toContain('Shut for good.');

    button(element, 'Try again').click();
    fixture.detectChanges();
    expect(form.state()).toBe('open');
    expect(form.form.controls.message.value).toBe('Shut for good.');
  });

  it('says so when the visitor has sent too many this hour', () => {
    const { form, element, send, setKind } = render({
      reply: problem(429, { error_code: 'RATE_LIMITED', detail: 'x' }),
    });
    setKind('closed');
    form.form.controls.message.setValue('Gone.');
    send();
    expect(text(element.querySelector('[role="alert"]'))).toContain(
      "You've sent several in the last hour. Please email us at",
    );
  });

  it('signed out, says what an account adds, and that it can’t be taken back', () => {
    const { element } = render();
    const account = element.querySelector('.report-form__account')!;
    expect(text(account)).toBe(
      "Sign in to follow this report and see our answer. Sent without signing in, it can't be changed or taken back later.",
    );
    expect(account.querySelector('a')?.getAttribute('href')).toBe(
      '/login?returnUrl=%2Fguide%2Fvenues%2Fthe-cuff',
    );
  });

  it('signed out with the switch off, shows only "Sign in to tell us"', () => {
    const { element } = render({ policy: { accepts_signed_out: false, message_max_length: 2000 } });
    expect(element.querySelector('form')).toBeNull();
    const signIn = element.querySelector('.report-form__sign-in-only a')!;
    expect(text(signIn)).toBe('Sign in to tell us');
    expect(signIn.getAttribute('href')).toBe('/login?returnUrl=%2Fguide%2Fvenues%2Fthe-cuff');
  });

  it('turns to "Sign in to tell us" when the switch went off after the form opened', () => {
    const { form, element, send, setKind } = render({
      reply: problem(401, { error_code: 'SIGN_IN_REQUIRED', detail: 'Sign in to tell us.' }),
    });
    setKind('closed');
    form.form.controls.message.setValue('Gone.');
    send();
    expect(text(element.querySelector('.report-form__sign-in-only'))).toBe('Sign in to tell us');
  });

  it('signed in, sends as the member even with the switch off, and points to their contributions', () => {
    const { form, element, sendReport, send, setKind } = render({
      authData: MEMBER,
      policy: { accepts_signed_out: false, message_max_length: 2000 },
    });
    expect(element.querySelector('.report-form__account')).toBeNull();
    setKind('closed');
    form.form.controls.message.setValue('Gone.');
    send();
    expect(sendReport.mock.calls[0][1]).toBe(true);
    expect(element.querySelector('[role="status"] a')?.getAttribute('href')).toBe('/account/contributions');
  });

  // Found in the 12/5 live walkthrough: a health listing's report isn't kept
  // with the account, so the thanks mustn't point to "Your contributions".
  it("signed in, about a health listing, says it won't be under their contributions", () => {
    const { form, element, send, setKind } = render({
      authData: MEMBER,
      target: { type: 'service_listing', id: 3 },
      reply: () => of({ kept_with_account: false }),
    });
    setKind('out_of_date');
    form.form.controls.message.setValue('New hours.');
    send();
    const thanks = element.querySelector('[role="status"]');
    expect(thanks?.querySelector('a')).toBeNull();
    expect(text(thanks)).toBe(
      "Thanks. We'll check it. We don't keep reports about health services with your account, so " +
        "this one won't be under Your contributions.",
    );
  });

  it('as the tip form: one message box, no kinds, no target, and another after sending', () => {
    const { fixture, form, element, sendReport, send } = render({ target: null });
    expect(text(element.querySelector('h3'))).toBe('Your tip');
    expect(element.querySelector('mat-radio-button')).toBeNull();
    expect(button(element, 'Cancel')).toBeUndefined();
    send();
    expect(text(element.querySelector('[data-field="message"]'))).toBe('Tell us what it is, and where.');
    form.form.controls.message.setValue('A new volleyball league in Ballard.');
    send();
    expect(sendReport).toHaveBeenCalledWith(
      {
        kind: 'tip',
        page_path: '/guide/venues/the-cuff',
        page_title: 'Tips',
        message: 'A new volleyball league in Ballard.',
        reply_email: '',
        website: '',
      },
      false,
    );
    button(element, 'Send another').click();
    fixture.detectChanges();
    expect(form.form.controls.message.value).toBe('');
    expect(element.querySelector('form')).not.toBeNull();
  });

  it('closes on Cancel', () => {
    const { element, closed } = render();
    button(element, 'Cancel').click();
    expect(closed).toHaveBeenCalled();
  });
});
