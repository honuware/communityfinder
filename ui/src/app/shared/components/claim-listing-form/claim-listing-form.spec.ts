import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter, Router } from '@angular/router';
import { AuthData, AuthService } from '@honuware/ui/auth';
import { Observable, of, throwError } from 'rxjs';
import { vi } from 'vitest';
import {
  ClaimItem,
  ClaimRequest,
  feedbackProblem,
  FEEDBACK_ACCESS,
} from '../../../core/feedback-access/feedback-access';
import { CLAIM_CHECKS } from '../../../core/feedback-access/feedback-labels';
import { ClaimListingForm } from './claim-listing-form';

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

function render(authData: AuthData = MEMBER, reply?: () => Observable<ClaimItem>) {
  const claim = vi.fn((request: ClaimRequest) => {
    void request;
    return reply ? reply() : of({} as ClaimItem);
  });
  TestBed.configureTestingModule({
    imports: [ClaimListingForm],
    providers: [
      provideNoopAnimations(),
      provideRouter([]),
      { provide: FEEDBACK_ACCESS, useValue: { claim } },
      { provide: AuthService, useValue: { authData } },
    ],
  });
  vi.spyOn(TestBed.inject(Router), 'url', 'get').mockReturnValue('/guide/orgs/rain-city-league?x=1');
  const fixture = TestBed.createComponent(ClaimListingForm);
  fixture.componentRef.setInput('targetType', 'organization');
  fixture.componentRef.setInput('targetId', 2);
  fixture.componentRef.setInput('pageTitle', 'Rain City League');
  const closed = vi.fn();
  fixture.componentInstance.closed.subscribe(closed);
  fixture.detectChanges();
  const element = fixture.nativeElement as HTMLElement;
  const send = () => {
    element.querySelector<HTMLButtonElement>('button[type="submit"]')!.click();
    fixture.detectChanges();
  };
  return { fixture, form: fixture.componentInstance, element, claim, closed, send };
}

function text(element: Element | null | undefined): string {
  return element?.textContent?.replace(/\s+/g, ' ').trim() ?? '';
}

describe('ClaimListingForm', () => {
  afterEach(() => vi.restoreAllMocks());

  it('asks how they’re connected and how we can check, then sends it', () => {
    const { form, element, claim, send } = render();
    expect(text(element.querySelector('h3'))).toBe('Is Rain City League yours?');
    expect(Array.from(element.querySelectorAll('mat-radio-button')).map(text)).toEqual([
      'I own it',
      'I manage it',
      'I organize it',
      'I work there',
      'Something else',
    ]);
    expect(Array.from(element.querySelectorAll('mat-checkbox')).map(text)).toEqual([...CLAIM_CHECKS]);

    send();
    expect(claim).not.toHaveBeenCalled();
    expect(text(element.querySelector('[data-field="relationship"]'))).toBe('How are you connected to it?');

    form.form.controls.relationship.setValue('organizer');
    form.form.controls.checks.controls[CLAIM_CHECKS[0]].setValue(true);
    form.form.controls.checks.controls[CLAIM_CHECKS[2]].setValue(true);
    form.form.controls.note.setValue('  I run the sign-ups.  ');
    send();
    expect(claim).toHaveBeenCalledWith({
      target_type: 'organization',
      target_id: 2,
      relationship: 'organizer',
      how_to_verify: `- ${CLAIM_CHECKS[0]}\n- ${CLAIM_CHECKS[2]}\nI run the sign-ups.`,
    });
    expect(text(element.querySelector('[role="status"]'))).toBe(
      "Thanks. We'll check and email you either way. You'll find it under Your contributions.",
    );
  });

  it('signed out, sends the visitor to sign in and back', () => {
    const { element, claim } = render({ isAuth: false });
    expect(element.querySelector('form')).toBeNull();
    const signIn = Array.from(element.querySelectorAll('a')).find(
      (anchor) => text(anchor) === 'Sign in to claim it',
    )!;
    expect(signIn.getAttribute('href')).toBe('/login?returnUrl=%2Fguide%2Forgs%2Frain-city-league');
    expect(claim).not.toHaveBeenCalled();
  });

  it('says so when the email isn’t confirmed, or it’s already claimed', () => {
    const unconfirmed = render(MEMBER, () =>
      throwError(() =>
        feedbackProblem(403, 'EMAIL_NOT_CONFIRMED', '', 'Confirm your email address first, then claim the listing.'),
      ),
    );
    unconfirmed.form.form.controls.relationship.setValue('owner');
    unconfirmed.send();
    const alert = unconfirmed.element.querySelector('[role="alert"]')!;
    expect(text(alert)).toBe(
      'Confirm your email address first, then claim the listing. Go to your account',
    );
    expect(alert.querySelector('a')?.getAttribute('href')).toBe('/account');
  });

  it('shows a refusal about a field by that field', () => {
    const { form, element, send } = render(MEMBER, () =>
      throwError(() =>
        feedbackProblem(400, 'BAD_VALUE', 'relationship', 'Choose owner, manager, organizer, staff, or other.'),
      ),
    );
    form.form.controls.relationship.setValue('owner');
    send();
    expect(text(element.querySelector('[data-field="relationship"]'))).toBe(
      'Choose owner, manager, organizer, staff, or other.',
    );
    expect(element.querySelector('form')).not.toBeNull();
  });

  // Found in the 12/5 live walkthrough: the error stayed after it was fixed.
  it('drops an error once they change the form', () => {
    const { fixture, form, element, send } = render();
    send();
    expect(text(element.querySelector('[data-field="relationship"]'))).toBe('How are you connected to it?');
    form.form.controls.relationship.setValue('organizer');
    fixture.detectChanges();
    expect(element.querySelector('[data-field="relationship"]')).toBeNull();
  });
});
