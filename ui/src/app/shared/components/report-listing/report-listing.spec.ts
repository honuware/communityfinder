import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter } from '@angular/router';
import { AuthData, AuthService } from '@honuware/ui/auth';
import { BehaviorSubject, of } from 'rxjs';
import { vi } from 'vitest';
import { FEEDBACK_ACCESS } from '../../../core/feedback-access/feedback-access';
import { ReportListing } from './report-listing';

describe('ReportListing', () => {
  it('opens the form in place, and closes it again', () => {
    const authData: AuthData = { isAuth: false };
    const getPolicy = vi.fn(() => of({ accepts_signed_out: true, message_max_length: 2000 }));
    TestBed.configureTestingModule({
      providers: [
        provideNoopAnimations(),
        provideRouter([]),
        { provide: FEEDBACK_ACCESS, useValue: { getPolicy } },
        { provide: AuthService, useValue: { authData, authData$: new BehaviorSubject(authData) } },
      ],
    });
    const fixture = TestBed.createComponent(ReportListing);
    fixture.componentRef.setInput('targetType', 'venue');
    fixture.componentRef.setInput('targetId', 4);
    fixture.componentRef.setInput('pageTitle', 'The Cuff');
    fixture.detectChanges();
    const element = fixture.nativeElement as HTMLElement;
    expect(element.getAttribute('data-target')).toBe('venue:4');
    expect(element.querySelector('app-report-listing-form')).toBeNull();
    expect(getPolicy).not.toHaveBeenCalled();

    element.querySelector<HTMLButtonElement>('.report-listing__link')!.click();
    fixture.detectChanges();
    expect(element.querySelector('app-report-listing-form')).not.toBeNull();
    expect(getPolicy).toHaveBeenCalled();

    Array.from(element.querySelectorAll('button'))
      .find((button) => button.textContent?.trim() === 'Cancel')!
      .click();
    fixture.detectChanges();
    expect(element.querySelector('app-report-listing-form')).toBeNull();
    expect(element.querySelector('.report-listing__link')).not.toBeNull();
  });
});
