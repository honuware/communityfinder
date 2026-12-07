import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { AuthData, AuthService } from '@honuware/ui/auth';
import { ToastService } from '@honuware/ui/foundation';
import { of, throwError } from 'rxjs';
import { vi } from 'vitest';
import { FEEDBACK_ACCESS, feedbackProblem } from '../../core/feedback-access/feedback-access';
import { FeedbackMockAccess } from '../../core/feedback-access/feedback-access.mock';
import { FeedbackMockStore } from '../../core/mock/feedback-mock-store';
import { FeedbackSettingsCard } from './feedback-settings-card';

const ADMIN: AuthData = {
  isAuth: true,
  personId: 1,
  firstName: 'Ada',
  lastName: 'Admin',
  email: 'ada@example.com',
  createdAt: '',
  isAdmin: true,
  roles: [],
  permissions: ['admin_portal'],
  mustChangePassword: false,
};

// CM1 §5.8: the Feedback card on Site settings.
describe('FeedbackSettingsCard', () => {
  async function render(seed: (store: FeedbackMockStore) => void = () => undefined) {
    TestBed.configureTestingModule({
      imports: [FeedbackSettingsCard],
      providers: [
        provideNoopAnimations(),
        { provide: AuthService, useValue: { authData: ADMIN, authData$: of(ADMIN) } },
        { provide: FEEDBACK_ACCESS, useClass: FeedbackMockAccess },
        // A real toast's snack bar holds whenStable() open until it closes.
        { provide: ToastService, useValue: { success: vi.fn(), error: vi.fn() } },
      ],
    });
    const store = TestBed.inject(FeedbackMockStore);
    seed(store);
    const fixture = TestBed.createComponent(FeedbackSettingsCard);
    const settle = async () => {
      fixture.detectChanges();
      await fixture.whenStable();
      fixture.detectChanges();
    };
    await settle();
    const element = fixture.nativeElement as HTMLElement;
    const field = (key: string) => element.querySelector<HTMLElement>(`[data-field="${key}"]`)!;
    const input = (key: string) => field(key).querySelector<HTMLInputElement>('input')!;
    const enter = async (key: string, value: string) => {
      input(key).value = value;
      input(key).dispatchEvent(new Event('input'));
      await settle();
    };
    const saveButton = () =>
      Array.from(element.querySelectorAll('button')).find((button) => button.textContent?.trim() === 'Save')!;
    const click = async (label: string) => {
      Array.from(element.querySelectorAll('button'))
        .find((button) => button.textContent?.trim() === label)!
        .click();
      await settle();
    };
    return { element, store, field, input, enter, saveButton, click, settle, toast: TestBed.inject(ToastService) };
  }

  function text(element: Element | null | undefined): string {
    return element?.textContent?.replace(/\s+/g, ' ').trim() ?? '';
  }

  afterEach(() => vi.restoreAllMocks());

  it('shows each setting with its default and range, and Save waits for a change', async () => {
    const { field, input, saveButton } = await render();
    expect(text(field('feedback_keep_days').querySelector('mat-label'))).toBe(
      'Keep decided reports and tips for (days)',
    );
    expect(input('feedback_keep_days').value).toBe('365');
    expect(text(field('feedback_keep_days').querySelector('mat-hint'))).toBe(
      'Default 365 · allowed 30 to 1825',
    );
    expect(input('feedback_message_max_length').value).toBe('2000');
    expect(input('feedback_signed_out_visitor_hourly').value).toBe('5');
    expect(input('feedback_signed_out_site_hourly').value).toBe('60');
    expect(input('feedback_member_hourly').value).toBe('20');
    expect(field('feedback_accept_signed_out').querySelector('button[role="switch"]')?.getAttribute('aria-checked')).toBe(
      'true',
    );
    expect(saveButton().disabled).toBe(true);
  });

  it('saves only what changed', async () => {
    const { field, store, enter, click, settle, toast } = await render();
    const saveSettings = vi.spyOn(TestBed.inject(FEEDBACK_ACCESS), 'saveSettings');
    await enter('feedback_keep_days', '400');
    field('feedback_accept_signed_out').querySelector<HTMLButtonElement>('button[role="switch"]')!.click();
    await settle();
    await click('Save');
    expect(saveSettings).toHaveBeenCalledWith({ feedback_keep_days: 400, feedback_accept_signed_out: false });
    expect(store.value('feedback_keep_days')).toBe(400);
    expect(store.acceptsSignedOut).toBe(false);
    expect(toast.success).toHaveBeenCalledWith('Saved.');
  });

  it('says what shortening the keeping period does', async () => {
    const { field, enter } = await render();
    await enter('feedback_keep_days', '90');
    expect(text(field('feedback_keep_days').querySelector('.feedback-settings__warning'))).toBe(
      'Shortening it: decided reports and tips older than 90 days go at the next nightly clean-up.',
    );
    await enter('feedback_keep_days', '400');
    expect(field('feedback_keep_days').querySelector('.feedback-settings__warning')).toBeNull();
  });

  it('refuses a number outside its range, or a blank, and saves nothing', async () => {
    const { field, store, enter, click } = await render();
    await enter('feedback_keep_days', '10');
    await enter('feedback_member_hourly', '');
    await click('Save');
    expect(text(field('feedback_keep_days').querySelector('.feedback-settings__error'))).toBe(
      'Enter a whole number from 30 to 1,825.',
    );
    expect(text(field('feedback_member_hourly').querySelector('.feedback-settings__error'))).toBe(
      'Enter a whole number from 1 to 100.',
    );
    expect(store.value('feedback_keep_days')).toBe(365);
  });

  it('fills in the defaults for a Save to apply', async () => {
    const { input, store, click, saveButton } = await render((store) => {
      store.save({ feedback_member_hourly: 50, feedback_accept_signed_out: false });
    });
    expect(input('feedback_member_hourly').value).toBe('50');
    await click('Reset to defaults');
    expect(input('feedback_member_hourly').value).toBe('20');
    expect(saveButton().disabled).toBe(false);
    await click('Save');
    expect(store.value('feedback_member_hourly')).toBe(20);
    expect(store.acceptsSignedOut).toBe(true);
  });

  it('shows a server refusal by the field it names', async () => {
    const { field, enter, click } = await render();
    vi.spyOn(TestBed.inject(FEEDBACK_ACCESS), 'saveSettings').mockReturnValue(
      throwError(() =>
        feedbackProblem(400, 'MEMBER_HOURLY_OUT_OF_RANGE', 'feedback_member_hourly', 'out of range'),
      ),
    );
    await enter('feedback_member_hourly', '30');
    await click('Save');
    expect(text(field('feedback_member_hourly').querySelector('.feedback-settings__error'))).toBe(
      'Enter a whole number from 1 to 100.',
    );
  });
});
