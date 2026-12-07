import {
  ClaimRelationship,
  ClaimStatus,
  EmailPace,
  ReportKind,
  ReportStatus,
  TargetType,
} from './feedback-access';

// The words the pages show for the feedback values (CM1 pin-downs 2, 8 and 12).

export const REPORT_KIND_LABELS: Record<ReportKind, string> = {
  closed: "It's closed",
  moved: 'It moved',
  out_of_date: 'Something here is wrong or out of date',
  new_info: "There's something new",
  tip: 'A tip',
  owner_update: 'An update from the owner',
  owner_confirmed: "Everything's still right",
  photo_removal: 'Remove a photo',
};

// A kind as it reads about this target: an event (one date) is cancelled, not
// closed (found in the 12/5 live walkthrough). The stored kind stays `closed`.
export function reportKindLabel(kind: ReportKind, targetType: TargetType | '' | null): string {
  return kind === 'closed' && targetType === 'event' ? "It's cancelled" : REPORT_KIND_LABELS[kind];
}

export const REPORT_STATUS_LABELS: Record<ReportStatus, string> = {
  new: 'Waiting for a look',
  resolved: 'Done',
  dismissed: 'Looked at, no change',
};

export const CLAIM_STATUS_LABELS: Record<ClaimStatus, string> = {
  pending: 'Waiting for a look',
  approved: 'Approved',
  rejected: 'Not approved',
  revoked: 'Ended',
};

export const RELATIONSHIP_LABELS: Record<ClaimRelationship, string> = {
  owner: 'I own it',
  manager: 'I manage it',
  organizer: 'I organize it',
  staff: 'I work there',
  other: 'Something else',
};

export const RELATIONSHIPS: readonly ClaimRelationship[] = ['owner', 'manager', 'organizer', 'staff', 'other'];

export const TARGET_TYPE_LABELS: Record<TargetType, string> = {
  venue: 'Venue',
  organization: 'Organization',
  place: 'Place',
  service_listing: 'Service',
  guide_page: 'Guide page',
  series: 'Series',
  event: 'Event',
};

export const EMAIL_PACE_LABELS: Record<EmailPace, string> = {
  every_item: 'Each one',
  hourly: 'At most hourly',
  daily: 'At most daily',
  none: "Never (I'll check the site)",
};

export const EMAIL_PACES: readonly EmailPace[] = ['every_item', 'hourly', 'daily', 'none'];

// The ways a claim can be checked (pin-down 8). The claimant ticks the ones
// they can do; the claim's how_to_verify carries the ticks and their note.
export const CLAIM_CHECKS: readonly string[] = [
  "My confirmed email is at the business's own domain",
  "I can post a code you give me from the business's official account",
  "The business can answer your message at its listed contact",
];

// The ticks and the note, as one how_to_verify text: one "- " line per tick,
// then the note.
export function howToVerifyText(checks: readonly string[], note: string): string {
  const lines = checks.map((check) => `- ${check}`);
  const trimmed = note.trim();
  return [...lines, ...(trimmed ? [trimmed] : [])].join('\n');
}

// The reverse: which ticks a how_to_verify text carries, and the rest as the
// note.
export function readHowToVerify(text: string): { checks: string[]; note: string } {
  const checks: string[] = [];
  const rest: string[] = [];
  for (const line of text.split('\n')) {
    const tick = line.startsWith('- ') ? line.slice(2) : null;
    if (tick !== null && CLAIM_CHECKS.includes(tick)) {
      checks.push(tick);
    } else {
      rest.push(line);
    }
  }
  return { checks, note: rest.join('\n').trim() };
}
