# Category icons

The outline icons are from [Tabler Icons](https://github.com/tabler/tabler-icons),
MIT licensed, copyright Paweł Kuna and contributors. Source tree
`61253b1946364dd4bb187b423eb43ff5b52ed8fd`: user-x, user-plus,
user-circle, world, apps, adjustments-horizontal and settings.

The weapon icon is [Pistol gun](https://game-icons.net/1x1/john-colburn/pistol-gun.html)
by John Colburn, from [Game-icons.net](https://github.com/game-icons/icons),
tree `82d948812bfe3f269ef8f731dcdb07b08160edc4`, licensed
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). Its original SVG
includes a background rectangle; the generator removes that rectangle and
uses the foreground as a tintable monochrome icon.

Run `tools/generate_category_icons.py` with Pillow and @resvg/resvg-js to
regenerate the native texture and preview sprite from these checked-in originals.
