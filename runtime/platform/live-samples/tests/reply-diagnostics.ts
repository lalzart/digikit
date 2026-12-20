import { word, type Session } from '@digi/test-support';
import { planSymbol, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';

/** Read the header and heartbeat as the CPU sees them in this OS 1.17 image. */
export async function replyDiagnostics(session: Session, plan: RuntimePlan) {
  const hasExtension = Object.keys(plan.symbols).some((key) => key.endsWith(':dl_reply_extension'));
  // Historical images kept these two adjacent words in the stock reply copy.
  const header = hasExtension
    ? planSymbol(plan, 'dl_reply_extension')
    : (await word(session, 0x4002dd62)) + 0xb4;
  return async (index: 0 | 1) => {
    const value = await word(session, header + 4 * index);
    return ((value >>> 16) | (value << 16)) >>> 0;
  };
}
