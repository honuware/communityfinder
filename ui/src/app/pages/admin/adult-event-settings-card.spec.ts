import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { Subject, throwError } from 'rxjs';
import { vi } from 'vitest';
import { ToastService } from '@honuware/ui/foundation';
import {
  AdultEventSettings,
  EVENTS_ADMIN_ACCESS,
} from '../../core/events-admin-access/events-admin-access';
import { provideEventsAdminAccess } from '../../core/events-admin-access/events-admin-access.providers';
import { AdultEventsMockStore } from '../../core/mock/adult-events-mock-store';
import { AdultEventSettingsCard } from './adult-event-settings-card';

function render() {
  TestBed.configureTestingModule({
    imports: [AdultEventSettingsCard],
    providers: [provideNoopAnimations(), provideEventsAdminAccess(true)],
  });
  const access = TestBed.inject(EVENTS_ADMIN_ACCESS);
  const success = vi.spyOn(TestBed.inject(ToastService), 'success');
  const fixture = TestBed.createComponent(AdultEventSettingsCard);
  fixture.detectChanges();
  const element = fixture.nativeElement as HTMLElement;
  return {
    access,
    success,
    element,
    store: TestBed.inject(AdultEventsMockStore),
    save: () => element.querySelector<HTMLButtonElement>('button[type="submit"]')!,
    tick: () => {
      element.querySelector<HTMLInputElement>('input[type="checkbox"]')!.click();
      fixture.detectChanges();
    },
    press: () => {
      element.querySelector<HTMLButtonElement>('button[type="submit"]')!.click();
      fixture.detectChanges();
    },
  };
}

describe('AdultEventSettingsCard', () => {
  afterEach(() => vi.restoreAllMocks());

  it('starts off, says what off means, and saves a change', () => {
    const card = render();
    expect(card.element.textContent).toContain('List 18+ events');
    expect(card.element.textContent).toContain(
      "When this is off, events marked 18+ aren't public anywhere.",
    );
    expect(card.save().disabled).toBe(true);
    card.tick();
    expect(card.save().disabled).toBe(false);
    card.press();
    expect(card.store.listed).toBe(true);
    expect(card.success).toHaveBeenCalledWith('Saved. 18+ events are listed now.');
    expect(card.save().disabled).toBe(true);
  });

  it('says so when it could not be saved', () => {
    const card = render();
    vi.spyOn(card.access, 'saveAdultEventSettings').mockReturnValue(
      throwError(() => new Error('offline')),
    );
    card.tick();
    card.press();
    expect(card.element.querySelector('.adult-event-settings__error')).not.toBeNull();
    expect(card.store.listed).toBe(false);
  });

  it("says so, with nothing to save, when the setting couldn't be loaded", () => {
    TestBed.configureTestingModule({
      imports: [AdultEventSettingsCard],
      providers: [
        provideNoopAnimations(),
        {
          provide: EVENTS_ADMIN_ACCESS,
          useValue: { getAdultEventSettings: () => throwError(() => new Error('offline')) },
        },
      ],
    });
    const fixture = TestBed.createComponent(AdultEventSettingsCard);
    fixture.detectChanges();
    const element = fixture.nativeElement as HTMLElement;
    expect(element.textContent).toContain("The setting couldn't be loaded. Please try again.");
    expect(element.querySelector('form')).toBeNull();
    expect(element.querySelector('mat-progress-spinner')).toBeNull();
  });
  it('waits while saving, clears the last error, and says when they stop being listed', () => {
    const card = render();
    const real = card.access.saveAdultEventSettings.bind(card.access);
    const save = vi
      .spyOn(card.access, 'saveAdultEventSettings')
      .mockReturnValue(throwError(() => new Error('offline')));
    card.tick();
    card.press();
    const reply = new Subject<AdultEventSettings>();
    save.mockReturnValue(reply);
    card.press();
    expect(card.save().disabled).toBe(true);
    expect(card.element.querySelector('.adult-event-settings__error')).toBeNull();
    reply.next({ adult_events_listed: true });
    reply.complete();
    save.mockImplementation(real);
    card.tick();
    card.press();
    expect(card.success).toHaveBeenLastCalledWith("Saved. 18+ events aren't public now.");
  });
});
