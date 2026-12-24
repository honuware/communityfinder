import { afterEveryRender, Directive, ElementRef, inject, input } from '@angular/core';

const MARKER_CLASS = 'app-required-marker';

/**
 * Marks the required dropdowns in @honuware/ui's table editor, which marks its
 * text boxes but not its dropdowns: Material's own asterisk on the label, and
 * `aria-required` on the dropdown. Takes the labels of the required ones.
 *
 * It works on the rendered page, as the library offers no way in. Remove it once
 * the library's hw-simple-enum marks its own.
 */
@Directive({ selector: '[appRequiredDropdowns]' })
export class RequiredDropdownsDirective {
  readonly labels = input.required<readonly string[]>({ alias: 'appRequiredDropdowns' });

  private host = inject<ElementRef<HTMLElement>>(ElementRef);

  constructor() {
    // The form comes and goes with the route and the schema.
    afterEveryRender({ write: () => this.mark() });
  }

  private mark(): void {
    for (const field of this.host.nativeElement.querySelectorAll('hw-simple-enum mat-form-field')) {
      const select = field.querySelector('mat-select');
      const name = field.querySelector('mat-label');
      if (!select || !name) continue;
      const required = this.labels().includes((name.textContent ?? '').trim());
      const marker = field.querySelector(`.${MARKER_CLASS}`);
      if (required && !marker) {
        const asterisk = document.createElement('span');
        asterisk.className = `${MARKER_CLASS} mat-mdc-form-field-required-marker mdc-floating-label--required`;
        asterisk.setAttribute('aria-hidden', 'true');
        name.after(asterisk);
        select.setAttribute('aria-required', 'true');
      } else if (!required && marker) {
        marker.remove();
        select.setAttribute('aria-required', 'false');
      }
    }
  }
}
