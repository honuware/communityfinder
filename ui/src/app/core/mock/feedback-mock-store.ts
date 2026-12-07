import { Injectable } from '@angular/core';
import {
  ClaimItem,
  EmailPace,
  feedbackProblem,
  FeedbackNumberSettingKey,
  FeedbackProblem,
  FeedbackSettings,
  FeedbackSettingsUpdate,
  ReportItem,
} from '../feedback-access/feedback-access';

// The server's ranges (feedback_settings.h), the mock's own copy. Pages never
// read them: they take them from the settings GET.
const RANGES: Record<FeedbackNumberSettingKey, { default: number; min: number; max: number; code: string }> = {
  feedback_keep_days: { default: 365, min: 30, max: 1825, code: 'KEEP_DAYS_OUT_OF_RANGE' },
  feedback_message_max_length: {
    default: 2000,
    min: 200,
    max: 5000,
    code: 'MESSAGE_MAX_LENGTH_OUT_OF_RANGE',
  },
  feedback_signed_out_visitor_hourly: {
    default: 5,
    min: 1,
    max: 50,
    code: 'SIGNED_OUT_VISITOR_HOURLY_OUT_OF_RANGE',
  },
  feedback_signed_out_site_hourly: {
    default: 60,
    min: 10,
    max: 1000,
    code: 'SIGNED_OUT_SITE_HOURLY_OUT_OF_RANGE',
  },
  feedback_member_hourly: { default: 20, min: 1, max: 100, code: 'MEMBER_HOURLY_OUT_OF_RANGE' },
};

const NUMBER_KEYS = Object.keys(RANGES) as FeedbackNumberSettingKey[];

// A stored report: the curators' view, plus who sent it.
export interface StoredReport extends ReportItem {
  person_id: number | null;
}

// The offline stand-in for listing_reports, listing_claims,
// feedback_email_paces and the feedback settings in config_secrets. One
// instance for the whole app, so a report sent from a listing page shows up on
// /admin/feedback and "Your contributions", and a setting saved on Site
// settings applies to the next report.
@Injectable({ providedIn: 'root' })
export class FeedbackMockStore {
  readonly reports: StoredReport[] = [];
  readonly claims: ClaimItem[] = [];
  readonly paces = new Map<number, EmailPace>();
  // Each report's send time, signed out and by member, for the hourly limits.
  readonly signedOutSendsUs: number[] = [];
  readonly memberSendsUs = new Map<number, number[]>();
  private nextReportId = 1;
  private nextClaimId = 1;
  private values: Record<FeedbackNumberSettingKey, number> = {
    feedback_keep_days: RANGES.feedback_keep_days.default,
    feedback_message_max_length: RANGES.feedback_message_max_length.default,
    feedback_signed_out_visitor_hourly: RANGES.feedback_signed_out_visitor_hourly.default,
    feedback_signed_out_site_hourly: RANGES.feedback_signed_out_site_hourly.default,
    feedback_member_hourly: RANGES.feedback_member_hourly.default,
  };
  private acceptSignedOut = true;

  reportId(): number {
    return this.nextReportId++;
  }

  claimId(): number {
    return this.nextClaimId++;
  }

  value(key: FeedbackNumberSettingKey): number {
    return this.values[key];
  }

  get acceptsSignedOut(): boolean {
    return this.acceptSignedOut;
  }

  settings(): FeedbackSettings {
    const number = (key: FeedbackNumberSettingKey) => ({
      value: this.values[key],
      default: RANGES[key].default,
      min: RANGES[key].min,
      max: RANGES[key].max,
    });
    return {
      feedback_keep_days: number('feedback_keep_days'),
      feedback_accept_signed_out: { value: this.acceptSignedOut, default: true },
      feedback_message_max_length: number('feedback_message_max_length'),
      feedback_signed_out_visitor_hourly: number('feedback_signed_out_visitor_hourly'),
      feedback_signed_out_site_hourly: number('feedback_signed_out_site_hourly'),
      feedback_member_hourly: number('feedback_member_hourly'),
    };
  }

  // The server's save: any out-of-range value saves nothing, and the problem
  // names the first.
  save(update: FeedbackSettingsUpdate): FeedbackProblem | null {
    for (const key of NUMBER_KEYS) {
      const value = update[key];
      if (value === undefined) continue;
      const range = RANGES[key];
      if (!Number.isInteger(value) || value < range.min || value > range.max) {
        return feedbackProblem(400, range.code, key, `${key} is outside its allowed range`);
      }
    }
    for (const key of NUMBER_KEYS) {
      const value = update[key];
      if (value !== undefined) this.values[key] = value;
    }
    if (update.feedback_accept_signed_out !== undefined) {
      this.acceptSignedOut = update.feedback_accept_signed_out;
    }
    return null;
  }
}
