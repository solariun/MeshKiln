# HTTP API

JSON in and out. A refusal is `{"error": "a sentence"}` with 4xx. Two optional headers:

- `X-Browser: RANDOM` marks requests as yours. Keep it secret: whoever has it can cancel them. No
  answer ever contains it.
- `X-Password` when a settings password is set.

A `POST`, `PUT` or `DELETE` coming from another website's page is refused.

## Make a model

```bash
curl -H "X-Browser: my-secret-1234" -F front=@cat.png -F name=Cat -F shape.steps=12 -F print.size=80 http://localhost:8080/api/jobs
```

| Request | |
|---|---|
| `POST /api/jobs` | Form fields: `front` (PNG or JPEG, required, or `statue` with the ID of your finished statue instead), `right`, `back`, `left`, `name`, `by`, and any `section.name` marked "per request" in `src/Params.cpp`. Answers 202 `{"id"}`. 413 or 415 not a usable picture, 422 a wrong value, a full queue, or several sides for an AI model that uses only the front, 503 the engine or weights are missing |
| `GET /api/jobs/ID` | One request as in the queue, with `params`: everything it is made with. For anyone who can see the queue |
| `GET /api/jobs/ID/picture` | The front picture of a request not finished yet, for its sender |
| `GET /api/jobs` | The whole queue, below |
| `DELETE /api/jobs/ID` | Cancel, stop or clear. Yours, or with the settings right |
| `POST /api/jobs/ID/first` | Make it next. Needs the settings right |
| `GET /api/jobs/ID/log` | The engine's output, as text |

`GET /api/jobs` answers `now`, `paused`, `concurrent`, `pictures` (everybody's, being drawn or waiting, before the next
model; `id` and `name` only for the owner; `takes` and `elapsed` in seconds), the lists `running`, `waiting` and `recent`,
`next_in` (when a request sent now would start) and `times` (seconds a run
of each kind took here, at 12 steps). A kind is the detail, then `-direct3d` or `-pixal3d`, then `-color`, then `-2v` to `-4v` when made from several views: `512-direct3d-color`, `1024-4v`. Every entry has `id, name, by, mine, state, ai, detail, steps,
color, views, created, started, finished, error, model`. Running ones add `progress` (0 to 1),
`stage`, `elapsed`, `left`, and `tail` when only the processor is still finishing it, which holds no place. Waiting ones add `position`, `starts_in`, `ready_in`, in seconds. The
times are missing until a similar model has been made once.

## Pictures from words

```bash
curl -H "X-Browser: my-secret-1234" -F picture=@cat.png -F "prompt=The same cat as a grey resin statue" -F shape=portrait http://localhost:8080/api/pictures
```

| Request | |
|---|---|
| `POST /api/pictures` | Form fields: `prompt` (required), `shape` (`portrait`, `square`, `landscape`), `seed`, and `picture` up to four times. Answers 202 `{"id"}` |
| `GET /api/pictures` | `items`: only those sent with your `X-Browser`, with `state, stage, progress, ahead, error`. `models`: the picture models, which are `ready` and `used`; `full` (`bytes`, `have`, `command`) where a model has files at full precision, and `precise` when those are the ones drawn with. `precision` is the setting, `standard` or `full`. `together`: how many pictures are drawn at the same time now, the setting `draw.concurrent` or fewer when no more copies of the model fit; `fit`: how many do fit in the graphics chip's memory, 0 where the system does not say. `state`: below |
| `POST /api/pictures` with `statue=on` | One `picture`, drawn as a grey statue, or with `color=on` as one painted in the picture's colors. `prompt` is then optional and says what to change, `name` names the model, `shape` follows the picture. The item has `statue`, `name`, `color` and `used` (its model was asked for, or another one was drawn). A model made from a grey statue gets no colored copy, whatever `texture.enabled` says; one from a painted statue does |
| `POST /api/pictures` with `sides` and `cols` | The `picture` of a statue holds several views in equal cells, `cols` in a row: `sides=front,right,back,left`, the front first. `original` is the picture as the person sent it, kept to show. A model of such a statue uses all its sides |
| `POST /api/pictures` with `turn` and `base` | For a statue. `turn=back` also draws the back, `turn=all` right, back and left, each from the finished front; `off` is the default, and it is ignored with `sides`. `base=on` puts a flat round base under it. The item has both, and `sides` |
| `POST /api/pictures/ID/again` | Yours once more from the same picture, with a new seed. For a statue `{"prompt": "without the hat"}` says what to change. Answers 202 `{"id"}` |
| `GET /api/pictures/ID/from` | The first picture it started from, for its owner only |
| `GET /api/pictures/ID/png` | The picture. Whoever has the address can see it |
| `DELETE /api/pictures/ID` | Stop or delete yours. A stopped one stays on the list; `?forget` takes it off too. The same for `DELETE /api/jobs/ID` |
| `POST /api/pictures/model` | `{"use": "flux2"}` turns another model on (`qwen`, `turbo`, `flux2`, `flux3`), loads it and draws a small test. `"precision": "full"` or `"standard"` chooses its files too; 422 when the full ones are not on the server. Needs the settings right |

`loaded` says whether the model in use is in memory now. `state` follows that change: `changing`, `online` or `failed` with `error`, `progress` (0 to 1), `since` and
`ended`, and `steps`, each with `label` and `state` (`done`, `now`, `todo`, `failed`).

## Finished models

| Request | |
|---|---|
| `GET /api/models?q=&filter=&sort=&page=&per=` | `filter`: `color`, `plain`, `tight`. `sort`: `new`, `name`, `size`. Answers `items, total, page, pages` |
| `POST /api/models?name=NAME` | Add an STL; the body is the file |
| `GET /api/models/ID` | Title, size in mm, volume in cm3, triangles, separate shells, `watertight`, `parts` (its pieces and pins) or `parts_error`, the settings it was made with (`params`), the type of the AI files (`weights`, from 2026-12-26 on) and `upright`: for a colored copy that came out leaning, the direction that is straight up for it as `[x, y, z]`, else null. `/glb` is the file as it came; the STL is already stood up |
| `GET /api/models/ID/stl`, `/obj`, `/glb`, `/thumb`, `/source` | Files. `?download` names the file; `?v=VERSION` lets browsers keep it |
| `POST /api/models/ID/print` | `{"print.size": "50", "print.base": "round"}` writes the STL again without the engine. A model in pieces is cut again; `cutting` is that request |
| `POST /api/models/ID/copy` | Like `print`, but saved as a new model, `title` naming it; the first stays. The change is in the new shape, so its `print.sharp` is 0 again. Answers 201 with the model |
| `POST /api/models/ID/cut` | `{"parts.cut": "few"}` (`normal`, `many`), also `parts.paint`, `parts.fit`, and `print.size` to size it first: cuts it into pieces, as a request in the queue. Answers 202 `{"id"}`. `parts.list` names the pieces in words, each with one of the colours of `/api/info`'s `pieces.paints`: `"RED: the head with the helmet; BLUE: the body; ORANGE: the spears on the back"`, two to seven, each colour once (422 otherwise); empty is the usual list, `pieces.normal` or `pieces.many` there. With `"parts.first": "on"` the model is only marked in those colours and nothing is cut: the model then has `marked` (`list`, `cut`, `tries`, `done`: its pieces follow these colours, `kept`: the numbers of the paintings that are kept, four at most, `use`: the one the cut follows) and `GET /api/models/ID/map` is the picture. The same request without `parts.first` cuts by exactly that picture, in seconds; with it again, the picture is painted once more and the earlier ones stay. A new size or sharpness drops the picture. In the queue such a request has `first` |
| `GET /api/models/ID/parts` | The pieces as a ZIP, with the pins and a list of what goes where |
| `GET /api/models/ID/map` | The model from four sides, each piece in its colour, as the picture model marked it (PNG): the painting the cut follows, or with `?n=2` that one of `marked.kept`; 404 when it was not marked or that one is not kept |
| `POST /api/models/ID/map` | `{"use": 2}`: the cut follows that kept painting from now on. Answers the model; 404 when it is not kept |
| `GET /api/models/ID/part?n=2`, `/assembled` | One piece as an STL (`n=0`: the pins, `n=100`: the snap test); all in place, the piece's number in each triangle's attribute |
| `POST /api/models/ID/rename` | `{"title": "New name"}` |
| `DELETE /api/models/ID` | Moves it to `.trash` in the finished models folder |

## Server and settings

`GET /api/info` tells what is missing (`faults`), whether color and high detail are installed,
page preferences, whether there is a password and whether you have the right. `GET /api/weights`
lists the AI model's files: types, sizes, links, which are installed (`ready`) and in use (`used`),
and in `extras` the other AI models; a file there with an empty `link` is not downloaded as it is but written by the installer. `model_faults` in `/api/info` says, for each of those, what keeps it from
working at a detail, with and without color; choose one per request with `shape.model`. `look_sides` in `/api/info` is true where Look-alike (`pixal3d`) takes several pictures:
the engine was built for it and the files are here. Then `back`, `right` and `left` may be sent with it as with Everyday, and a statue brings all its sides; else such a request is refused (422, or 503 naming the missing file) and a statue gives its front.
`GET /api/jobs` says in `ai` which type is in use, whether it works, and which are complete.
`GET /api/memory` says how full the graphics chip and the memory are, in bytes, for everyone: `chip` with `total`, `used`, `other`, `free`
and `parts`, one `{kind, bytes}` for each program the server started that holds some (`picture`: a picture model, `shape`: a 3D model being made);
`ram` with `total`, `used`, `chip` (what the graphics chip took from it), `other`, `kept` (files Linux keeps ready and gives back), `free` and `parts` with `{kind, bytes, files}`.
`chip` is there on Linux with an AMD chip, `ram` on Linux. At most a second old.
`plan` is what the work may take: `pictures` `{copies, each, kept}` and `shapes` `{jobs, asked, kept, kind, each, peaks, rams, measured}`, where `jobs` is how many 3D models
are made at the same time (`asked` is the setting; fewer where no more fit), `kept` what the picture model keeps on the chip beside them (0 where it leaves for them),
and `peaks` and `rams` the most each kind (`512`, `1024-color`, `1024-direct3d`) holds on the chip and in memory of its own; `measured` names the kinds made on this server.
`room` is what the page works out the fit from: `chip` (bytes the graphics chip may use, 0 where the system does not say: then nothing is greyed), `ram`, `shared`
(the chip takes its memory from the computer's), `rest` (bytes counted for everything else), `jobs`, `beside`, `painter`, `precision`, `maker`, `grid`, `color` as set now,
`painters` `{id: {standard: {files, each}, full, measured}}` and the same `peaks` and `rams`.
`plan` says what the work may take on the chip: `pictures` with `copies` (drawn at the same time), `each` (bytes while one draws) and `kept` (bytes that stay while 3D models are made);
`shapes` with `jobs` (made at the same time), `kind` (as in `times`: `512`, `1024-color`) and `each`, the most one of that kind held, 0 before any was made.
`POST /api/weights` with `{"use": "f16"}` changes to a type that is on the server, from the next model on. `/api/settings` and
below is INIx: see `external/INIx/docs/SCHEMA.md`.
