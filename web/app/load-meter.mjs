// The text and colour of the audio load meter (as MainComponent::paint). `load`: percent of the audio deadline, or null when the
// browser's clock cannot measure it; `dropouts`: gaps the device reported.
export function loadText(load, dropouts = 0) {
  const parts = [];
  if (load !== null) parts.push(`Audio CPU ${load} %`);
  if (dropouts > 0) parts.push(`${dropouts} ${dropouts === 1 ? 'dropout' : 'dropouts'}`);
  return { text: parts.join('   '), level: load >= 90 ? 'over' : load >= 70 ? 'high' : '' };
}
