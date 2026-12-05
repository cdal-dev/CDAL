<script lang="ts">
  // Stroke icons (24x24 grid, 2px lines), drawn for Studio.
  const paths: Record<string, string> = {
    home: "M4 11l8-7 8 7M6 9.5V20h12V9.5",
    setup: "M12 3v3M12 18v3M3 12h3M18 12h3M5.6 5.6l2.1 2.1M16.3 16.3l2.1 2.1M5.6 18.4l2.1-2.1M16.3 7.7l2.1-2.1M12 8a4 4 0 1 0 0 8 4 4 0 0 0 0-8z",
    start: "M5 12h14M13 6l6 6-6 6",
    map: "M9 4 3 6v14l6-2 6 2 6-2V4l-6 2-6-2zM9 4v14M15 6v14",
    check: "M5 12.5l4.5 4.5L19 7.5",
    ship: "M4 15l8 5 8-5M12 4v12M8 8l4-4 4 4",
    ids: "M4 6h16M4 12h16M4 18h10",
    log: "M5 5h14v14H5zM8 9h8M8 13h8M8 17h5",
    history: "M3 12a9 9 0 1 0 3-6.7L3 8M3 3v5h5M12 7v5l3 2",
    settings: "M4 7h10M18 7h2M4 17h4M12 17h8M14 5v4M8 15v4",
    search: "M11 4a7 7 0 1 0 0 14 7 7 0 0 0 0-14zM20 20l-4-4",
    folder: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z",
    copy: "M9 9h10v10H9zM5 15V5h10",
    ok: "M5 12.5l4.5 4.5L19 7.5",
    warn: "M12 4 2.5 20h19L12 4zM12 10v4M12 17h.01",
    fail: "M6 6l12 12M18 6 6 18",
    info: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18zM12 11v6M12 7.5h.01",
    plus: "M12 5v14M5 12h14",
    trash: "M5 7h14M10 11v6M14 11v6M7 7l1 13h8l1-13M9 7V4h6v3",
    star: "M12 3.5l2.6 5.5 6 .8-4.4 4.1 1.1 5.9L12 17l-5.3 2.8 1.1-5.9L3.4 9.8l6-.8z",
    refresh: "M20 11a8 8 0 1 0-2.3 5.7M20 4v7h-7",
    code: "M9 8l-4 4 4 4M15 8l4 4-4 4",
    wand: "M5 19 15 9M14 4v2M19 9h2M17.5 6.5 19 5M12 3l.5 1M20 12l1 .5",
    external: "M14 4h6v6M20 4l-9 9M18 14v5H5V6h5",
    file: "M6 3h8l4 4v14H6zM14 3v4h4",
    robot: "M7 9h10v9H7zM12 5v4M9 13h.01M15 13h.01M4 13v3M20 13v3",
    play: "M7 5l12 7-12 7z",
    activity: "M22 12h-4l-3 9L9 3l-3 9H2",
    x: "M6 6l12 12M18 6 6 18",
  };
  let { name, size = 18, stroke = 2 }: { name: string; size?: number; stroke?: number } = $props();
</script>

<svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width={stroke} stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
  <path d={paths[name] ?? paths.info} />
</svg>
