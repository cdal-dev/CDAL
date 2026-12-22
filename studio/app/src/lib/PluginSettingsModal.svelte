<script lang="ts">
  // Edits the settings a C++ plugin describes in its DLL. Saves only what changed, to <plugin>.dll.ini.
  import Icon from "./Icon.svelte";
  import { api, type PluginSettings } from "./api";
  import { store } from "./store.svelte";
  import { t } from "./i18n.svelte";

  let { page, game, onclose, onsaved }: {
    page: PluginSettings;
    game: string;
    onclose: () => void;
    onsaved: (p: PluginSettings) => void;
  } = $props();

  // The modal opens anew for every page, so the first values are the right ones to start from.
  // svelte-ignore state_referenced_locally
  let values = $state(page.items.map((i) => i.value));
  let saving = $state(false);
  const changed = $derived(page.items.map((_, i) => i).filter((i) => values[i] !== page.items[i].value));
  const defaults = $derived(page.items.every((item, i) => values[i] === item.default));

  async function save() {
    if (saving || !changed.length) return;
    saving = true;
    try {
      const saved = await api.pluginSettingsSave(game, page.file, changed.map((i) => [page.items[i].section, page.items[i].key, values[i]]));
      store.toast(t("Saved {title}. The game reads it the next time it starts.", { title: saved.title }));
      onsaved(saved);
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      saving = false;
    }
  }

  const close = () => { if (!saving) onclose(); };
</script>

<svelte:window onkeydown={(e) => { if (e.key === "Escape") close(); }} />

<!-- svelte-ignore a11y_click_events_have_key_events -->
<!-- svelte-ignore a11y_no_static_element_interactions -->
<div class="backdrop" onclick={(e) => { if (e.target === e.currentTarget) close(); }}>
  <div class="modal card" role="dialog" aria-modal="true" aria-labelledby="plugin-settings-title">
    <div class="head">
      <div class="grow">
        <h2 id="plugin-settings-title">{page.title}</h2>
        <p class="muted mono small">{page.file}.ini</p>
      </div>
      <button class="ghost small" aria-label={t("Close")} onclick={close} disabled={saving}><Icon name="x" size={16} /></button>
    </div>

    <div class="rows">
      {#each page.items as item, i (i)}
        {@const id = `plugin-setting-${i}`}
        {#if item.kind === "section"}
          <h3>{item.label}</h3>
        {:else if item.kind === "separator"}
          <hr />
        {:else if item.kind === "text"}
          <p class="muted">{item.label}</p>
        {:else}
          <div class="setting">
            <label for={id}>{item.label}</label>
            <div class="control">
              {#if item.kind === "checkbox"}
                <button {id} class="switch" role="switch" aria-checked={values[i] === "1"} aria-label={item.label}
                  onclick={() => (values[i] = values[i] === "1" ? "0" : "1")}></button>
              {:else if item.kind === "slider"}
                <input {id} type="range" min={item.min} max={item.max} step={item.step || "any"} value={values[i]}
                  oninput={(e) => (values[i] = String(Number(Number(e.currentTarget.value).toFixed(6))))} />
                <span class="mono num">{item.step ? values[i] : Number(values[i]).toFixed(2)}</span>
              {:else if item.kind === "combo"}
                <select {id} bind:value={values[i]}>
                  {#each item.choices as choice, n (n)}<option value={String(n + 1)}>{choice}</option>{/each}
                </select>
              {:else if item.kind === "color"}
                <input type="color" aria-label={item.label} value={values[i].slice(0, 7).toLowerCase()}
                  oninput={(e) => (values[i] = e.currentTarget.value.toUpperCase() + (values[i].slice(7) || "FF"))} />
                <input {id} class="mono" maxlength="9" bind:value={values[i]} />
              {:else}
                <input {id} class:mono={item.kind === "hotkey"} maxlength="191" bind:value={values[i]}
                  placeholder={item.kind === "hotkey" ? t("No key. Type one, such as F8 or Ctrl+Shift+T") : ""} />
              {/if}
            </div>
          </div>
        {/if}
      {/each}
    </div>

    <div class="foot">
      <button class="ghost" disabled={saving || defaults} onclick={() => (values = page.items.map((i) => i.default))}>{t("Reset to defaults")}</button>
      <span class="grow"></span>
      <button onclick={close} disabled={saving}>{t("Cancel")}</button>
      <button class="primary" onclick={save} disabled={saving || !changed.length}>{#if saving}<span class="spin"></span>{/if}{t("Save")}</button>
    </div>
  </div>
</div>

<style>
  .backdrop {
    position: fixed;
    inset: 0;
    z-index: 60;
    background: rgba(0, 0, 0, .62);
    display: grid;
    place-items: center;
    padding: 20px;
  }
  .modal {
    width: 100%;
    max-width: 600px;
    max-height: calc(100vh - 40px);
    padding: 20px 22px;
    display: grid;
    grid-template-rows: auto minmax(0, 1fr) auto;
    gap: 14px;
    background: var(--side);
    border-color: var(--line2);
  }
  .head { display: flex; align-items: flex-start; gap: 12px; }
  .head h2 { font-size: 17px; margin-bottom: 2px; }
  .rows { overflow: auto; display: grid; align-content: start; }
  h3 { font-size: 13px; font-weight: 600; margin: 14px 0 4px; }
  h3:first-child { margin-top: 0; }
  hr { width: 100%; border: none; border-top: 1px solid var(--line); margin: 8px 0; }
  .setting { display: grid; grid-template-columns: minmax(0, 1fr) minmax(0, 1.2fr); gap: 14px; align-items: center; padding: 7px 0; }
  .setting label { overflow-wrap: anywhere; }
  .control { display: flex; align-items: center; justify-content: flex-end; gap: 10px; min-width: 0; padding-right: 4px; }
  .control select, .control input:not([type="color"]) { flex: 1; min-width: 0; }
  .control input[type="color"] { width: 38px; height: 28px; padding: 2px; }
  .num { min-width: 44px; text-align: right; }
  .foot { display: flex; align-items: center; gap: 8px; }
  @media (max-width: 520px) {
    .setting { grid-template-columns: 1fr; gap: 4px; }
    .control { justify-content: flex-start; }
  }
</style>
