import { AfterViewInit, Component, ElementRef, inject } from '@angular/core';
import { CheckEmailComponent } from '@honuware/ui/auth';

// @honuware/ui's "Check your email" page. Registering leads here without a page
// load, so nothing told a screen reader the page had changed: the heading takes
// the focus, and is read out.
@Component({
  selector: 'app-check-email',
  imports: [CheckEmailComponent],
  template: `<hw-check-email />`,
})
export class CheckEmailPage implements AfterViewInit {
  private readonly host = inject<ElementRef<HTMLElement>>(ElementRef);

  ngAfterViewInit(): void {
    const heading = this.host.nativeElement.querySelector('h1');
    if (heading) {
      heading.tabIndex = -1; // focusable from here, but not a Tab stop
      heading.focus();
    }
  }
}
