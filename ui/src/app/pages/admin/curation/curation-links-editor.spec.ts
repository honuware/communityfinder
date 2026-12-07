import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { firstValueFrom } from 'rxjs';
import { vi } from 'vitest';
import { CrudAccess } from '@honuware/ui/access';
import { ToastService } from '@honuware/ui/foundation';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { HONUWARE_MOCK_OPTIONS } from '../../../core/mock/honuware-mock';
import { dataResultsToRecords } from '../../../core/types/events.types';
import { CurationLinksEditor, linkProblem } from './curation-links-editor';

// The Sapphic scene (9) has two links in the demo data.
const SAPPHIC = '9';

async function create(ownerColumn = 'scene_tag_id', ownerId = SAPPHIC) {
  let crud!: CrudAccess;
  const toast = { success: vi.fn(), error: vi.fn() };
  TestBed.configureTestingModule({
    providers: [
      provideNoopAnimations(),
      provideHonuwareAccessMock(HONUWARE_MOCK_OPTIONS, (mocks) => (crud = mocks.crud)),
      { provide: ToastService, useValue: toast },
    ],
  });
  const fixture = TestBed.createComponent(CurationLinksEditor);
  fixture.componentRef.setInput('ownerColumn', ownerColumn);
  fixture.componentRef.setInput('ownerId', ownerId);
  const settle = async () => {
    fixture.detectChanges();
    await fixture.whenStable();
    fixture.detectChanges();
  };
  await settle();
  const element = fixture.nativeElement as HTMLElement;
  return {
    crud,
    toast,
    fixture,
    editor: fixture.componentInstance,
    element,
    settle,
    labels: () => Array.from(element.querySelectorAll('.links-editor__label')).map(text),
    button: (scope: Element, label: string) =>
      Array.from(scope.querySelectorAll<HTMLButtonElement>('button')).find(
        (button) => text(button) === label,
      )!,
  };
}

function text(element: Element | null | undefined): string {
  return (element?.textContent ?? '').replace(/\s+/g, ' ').trim();
}

async function linksOf(crud: CrudAccess, sceneId: string) {
  const rows = dataResultsToRecords(await firstValueFrom(crud.getTableRows('guide_links')));
  return rows
    .filter((row) => row['scene_tag_id'] === sceneId)
    .sort((a, b) => Number(a['sort_order']) - Number(b['sort_order']));
}

describe('CurationLinksEditor (AD1)', () => {
  it('lists the owner’s links in order', async () => {
    const view = await create();
    expect(view.labels()).toEqual(['Sapphic Seattle calendar', 'Sapphic meetups']);
    expect(text(view.element.querySelector('.links-editor__platform'))).toBe('Website');
  });

  it('adds a link at the end, under its owner', async () => {
    const view = await create();
    view.editor.addForm.setValue({
      label: 'Sapphic Discord',
      url: 'https://example.org/sapphic-discord',
      platform: 'discord',
    });
    await view.settle();
    view.button(view.element.querySelector('.links-editor__add')!, 'Add link').click();
    await view.settle();
    const links = await linksOf(view.crud, SAPPHIC);
    expect(links.map((link) => link['label'])).toEqual([
      'Sapphic Seattle calendar',
      'Sapphic meetups',
      'Sapphic Discord',
    ]);
    expect(links[2]).toMatchObject({
      scene_tag_id: SAPPHIC,
      platform: 'discord',
      url: 'https://example.org/sapphic-discord',
    });
    expect(view.labels().at(-1)).toBe('Sapphic Discord');
    expect(view.toast.success).toHaveBeenCalledWith('Link added.');
  });

  it("won't add a link without its text or a web address", async () => {
    const view = await create();
    view.editor.addForm.setValue({ label: '', url: 'example.org', platform: 'website' });
    view.button(view.element.querySelector('.links-editor__add')!, 'Add link').click();
    await view.settle();
    expect(text(view.element.querySelector('.links-editor__add .links-editor__error'))).toBe(
      "Give the link its text, like the group's name.",
    );
    expect((await linksOf(view.crud, SAPPHIC)).length).toBe(2);
  });

  it('edits a link in place, and moves one down', async () => {
    const view = await create();
    const first = () => view.element.querySelector('.links-editor__row')!;
    view.button(first(), 'Edit').click();
    await view.settle();
    view.editor.editForm.setValue({
      label: 'Sapphic calendar',
      url: 'https://example.org/sapphic-calendar',
      platform: 'website',
    });
    view.button(first(), 'Save').click();
    await view.settle();
    expect(view.labels()[0]).toBe('Sapphic calendar');

    view.button(first(), 'Down').click();
    await view.settle();
    expect(view.labels()).toEqual(['Sapphic meetups', 'Sapphic calendar']);
    expect((await linksOf(view.crud, SAPPHIC)).map((link) => link['label'])).toEqual([
      'Sapphic meetups',
      'Sapphic calendar',
    ]);
  });

  it('removes a link after asking', async () => {
    const view = await create();
    const first = view.element.querySelector('.links-editor__row')!;
    view.button(first, 'Remove').click();
    await view.settle();
    const confirm = view.element.querySelector('[role="alertdialog"]')!;
    expect(text(confirm)).toContain('Remove Sapphic Seattle calendar?');
    expect(text(document.getElementById(confirm.getAttribute('aria-labelledby')!))).toContain(
      'Remove Sapphic Seattle calendar?',
    );
    // The confirm holds the focus on its safe choice; Escape hands it back.
    expect(document.activeElement).toBe(view.button(confirm, 'Keep it'));
    view.button(confirm, 'Keep it').dispatchEvent(
      new KeyboardEvent('keydown', { key: 'Escape', bubbles: true }),
    );
    await view.settle();
    expect(view.element.querySelector('[role="alertdialog"]')).toBeNull();
    expect(document.activeElement).toBe(view.button(first, 'Remove'));

    view.button(first, 'Remove').click();
    await view.settle();
    view.button(view.element, 'Remove it').click();
    await view.settle();
    expect(view.labels()).toEqual(['Sapphic meetups']);
    expect((await linksOf(view.crud, SAPPHIC)).length).toBe(1);
  });

  it("names the link on each row's buttons, for a screen reader", async () => {
    const view = await create();
    const first = view.element.querySelector('.links-editor__row')!;
    const labels = Array.from(first.querySelectorAll('button')).map((button) =>
      button.getAttribute('aria-label'),
    );
    expect(labels).toEqual([
      'Move Sapphic Seattle calendar up',
      'Move Sapphic Seattle calendar down',
      'Edit Sapphic Seattle calendar',
      'Remove Sapphic Seattle calendar',
    ]);
  });

  it("shows the latest owner's links when the owner changes mid-read", async () => {
    const view = await create();
    view.fixture.componentRef.setInput('ownerId', '1');
    view.fixture.componentRef.setInput('ownerId', SAPPHIC);
    await view.settle();
    expect(view.labels()).toEqual(['Sapphic Seattle calendar', 'Sapphic meetups']);
  });

  it('checks a link before it is saved', () => {
    expect(linkProblem({ label: 'Site', url: 'https://example.org', platform: 'website' })).toBe(
      '',
    );
    expect(linkProblem({ label: 'Site', url: 'ftp://example.org', platform: 'website' })).toBe(
      'The address must start with https:// (or http://).',
    );
    expect(linkProblem({ label: 'Site', url: 'https://example.org', platform: 'myspace' })).toBe(
      'Pick where the link goes.',
    );
  });
});
