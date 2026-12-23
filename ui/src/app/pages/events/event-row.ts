import { Component, computed, inject, input } from '@angular/core';
import { RouterLink } from '@angular/router';
import { AdultBadge } from '../../shared/components/adult-badge/adult-badge';
import { EventPhotos, LIST_THUMB_SIZE } from '../../core/services/event-photos.service';
import { PublicEvent } from '../../core/types/events.types';
import {
  EMPTY_VOCABULARIES,
  EventVocabularies,
  vocabularyLabel,
} from '../../core/services/event-vocabularies.service';
import { eventHasEnded, eventPagePath } from '../../core/utils/event-links';
import {
  formatEventShortDate,
  formatEventTimeRange,
  nowUs,
} from '../../core/utils/events-date.utils';
import { tagChips } from './events-view';

// One event in a list: photo thumb, time, title, place, neighborhood, and
// its category / scene chips (each a link to that filtered list). The list
// page groups rows under day headers; the series page and the past list pass
// `showDate`. An event that's over is muted (EV4 OQ7). The thumb is the photo
// the server picked (its own, else its series', else its venue's: CM3 OQ2);
// with none, the tile keeps its gradient and no image is asked for.
@Component({
  selector: 'app-event-row',
  imports: [RouterLink, AdultBadge],
  templateUrl: './event-row.html',
  styleUrl: './event-row.scss',
})
export class EventRow {
  private photos = inject(EventPhotos);

  readonly event = input.required<PublicEvent>();
  readonly vocabularies = input<EventVocabularies>(EMPTY_VOCABULARIES);
  // Name the day too, where no day header sits above the row.
  readonly showDate = input(false);

  readonly pagePath = computed(() => eventPagePath(this.event().id));
  // Read when the event arrives.
  readonly hasEnded = computed(() => eventHasEnded(this.event(), nowUs()));
  readonly photoUrl = computed(() => this.photos.photoFor(this.event(), LIST_THUMB_SIZE));
  readonly when = computed(() => {
    const event = this.event();
    const times = formatEventTimeRange(event.starts_at_us, event.ends_at_us);
    return this.showDate() ? `${formatEventShortDate(event.starts_at_us)} · ${times}` : times;
  });
  readonly place = computed(() => this.event().venue_name || this.event().location_text);
  readonly neighborhood = computed(() => {
    const slug = this.event().neighborhood_slug;
    return slug ? { slug, label: vocabularyLabel(this.vocabularies().neighborhoods, slug) } : null;
  });
  readonly chips = computed(() => tagChips(this.event(), this.vocabularies()));
}
