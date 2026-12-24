import { Component, signal } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideRouter, Router } from '@angular/router';
import { vi } from 'vitest';
import { ADULT_OK_STORAGE_KEY, AdultGate } from './adult-gate';

// Counts how many times the gated body has been created.
let bodiesCreated = 0;

@Component({ selector: 'app-gated-body', template: '<p class="gated-body">Inside</p>' })
class GatedBody {
  constructor() {
    bodiesCreated++;
  }
}

@Component({
  imports: [AdultGate, GatedBody],
  template: `
    <app-adult-gate [adult]="adult()">
      <ng-template><app-gated-body /></ng-template>
    </app-adult-gate>
  `,
})
class Host {
  readonly adult = signal(true);
}

@Component({
  imports: [AdultGate, GatedBody],
  template: `
    <app-adult-gate heading="18+ event" message="For adults." backPath="/events">
      <ng-template><app-gated-body /></ng-template>
    </app-adult-gate>
  `,
})
class EventHost {}

@Component({
  imports: [AdultGate],
  template: `
    <app-adult-gate heading="18+ event">
      <ng-template><h1>Rope Basics Workshop</h1></ng-template>
    </app-adult-gate>
  `,
})
class HeadingHost {}

function render(adult = true) {
  TestBed.configureTestingModule({ providers: [provideRouter([])] });
  const fixture = TestBed.createComponent(Host);
  fixture.componentInstance.adult.set(adult);
  fixture.detectChanges();
  const element = fixture.nativeElement as HTMLElement;
  return {
    fixture,
    element,
    gate: () => element.querySelector('.adult-gate'),
    body: () => element.querySelector('.gated-body'),
    click: (selector: string) => {
      element.querySelector<HTMLButtonElement>(selector)!.click();
      fixture.detectChanges();
    },
  };
}

describe('AdultGate', () => {
  beforeEach(() => {
    sessionStorage.clear();
    bodiesCreated = 0;
  });
  afterEach(() => vi.restoreAllMocks());

  it("asks first, and doesn't even create the body until the reader says yes", () => {
    const page = render();
    expect(page.gate()?.textContent).toContain('18+ section');
    expect(page.body()).toBeNull();
    expect(bodiesCreated).toBe(0);
  });

  it('shows the body on yes, and remembers it for this tab only', () => {
    const page = render();
    page.click('.adult-gate__accept');
    expect(page.gate()).toBeNull();
    expect(page.body()?.textContent).toBe('Inside');
    expect(sessionStorage.getItem(ADULT_OK_STORAGE_KEY)).toBe('true');
    expect(localStorage.getItem(ADULT_OK_STORAGE_KEY)).toBeNull();
  });

  it("doesn't ask again once answered in this tab", () => {
    sessionStorage.setItem(ADULT_OK_STORAGE_KEY, 'true');
    const page = render();
    expect(page.gate()).toBeNull();
    expect(page.body()).not.toBeNull();
  });

  it('takes the reader back to the guide on no, still without the body', () => {
    const page = render();
    const navigate = vi.spyOn(TestBed.inject(Router), 'navigateByUrl').mockResolvedValue(true);
    page.click('.adult-gate__decline');
    expect(navigate).toHaveBeenCalledWith('/guide');
    expect(page.body()).toBeNull();
    expect(sessionStorage.getItem(ADULT_OK_STORAGE_KEY)).toBeNull();
  });

  it('passes content that is not adult straight through, without asking', () => {
    const page = render(false);
    expect(page.gate()).toBeNull();
    expect(page.body()).not.toBeNull();
    expect(sessionStorage.getItem(ADULT_OK_STORAGE_KEY)).toBeNull();
  });

  it('still opens on yes when the browser blocks storage', () => {
    vi.spyOn(Storage.prototype, 'getItem').mockImplementation(() => {
      throw new Error('blocked');
    });
    vi.spyOn(Storage.prototype, 'setItem').mockImplementation(() => {
      throw new Error('blocked');
    });
    const page = render();
    expect(page.gate()).not.toBeNull();
    page.click('.adult-gate__accept');
    expect(page.body()).not.toBeNull();
  });

  // Break-it B3: the accepted button goes away, and the focus must not go with it.
  it('moves the focus to the page behind it on yes, to its heading if it has one', () => {
    TestBed.configureTestingModule({ providers: [provideRouter([])] });
    const fixture = TestBed.createComponent(HeadingHost);
    const element = fixture.nativeElement as HTMLElement;
    document.body.appendChild(element);
    try {
      fixture.detectChanges();
      const accept = element.querySelector<HTMLButtonElement>('.adult-gate__accept')!;
      accept.focus();
      accept.click();
      fixture.detectChanges();
      TestBed.tick();
      expect(document.activeElement).toBe(element.querySelector('h1'));
      expect(document.activeElement?.textContent).toBe('Rope Basics Workshop');
    } finally {
      element.remove();
    }
  });

  it('moves the focus to the body itself when it has no heading, and only on yes', () => {
    const page = render();
    document.body.appendChild(page.element);
    try {
      page.click('.adult-gate__accept');
      TestBed.tick();
      expect(document.activeElement).toBe(page.element.querySelector('app-adult-gate'));
    } finally {
      page.element.remove();
    }
    // Already answered in this tab: arriving moves nothing.
    TestBed.resetTestingModule();
    const again = render();
    document.body.appendChild(again.element);
    try {
      TestBed.tick();
      expect(document.activeElement).toBe(document.body);
    } finally {
      again.element.remove();
    }
  });

  // EV7.
  it("takes a page's own words and way back", () => {
    TestBed.configureTestingModule({ providers: [provideRouter([])] });
    const navigate = vi.spyOn(TestBed.inject(Router), 'navigateByUrl').mockResolvedValue(true);
    const fixture = TestBed.createComponent(EventHost);
    fixture.detectChanges();
    const element = fixture.nativeElement as HTMLElement;
    expect(element.querySelector('h1')?.textContent).toBe('18+ event');
    expect(element.textContent).toContain('For adults.');
    expect(element.textContent).not.toContain('This part of the guide');
    element.querySelector<HTMLButtonElement>('.adult-gate__decline')!.click();
    expect(navigate).toHaveBeenCalledWith('/events');
  });
  it("offers no account setting on the guide's own gate", () => {
    const { element } = render();
    expect(element.querySelector('.adult-gate')).not.toBeNull();
    expect(element.querySelector('app-adult-gate-hint')).toBeNull();
  });
});
