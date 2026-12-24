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
| `POST /api/jobs` | Form fields: `front` (PNG or JPEG, required), `right`, `back`, `left`, `name`, `by`, and any `section.name` marked "per request" in `src/Params.cpp`. Answers 202 `{"id"}`. 413 or 415 not a usable picture, 422 a wrong value or a full queue, 503 the engine or weights are missing |
| `GET /api/jobs` | The whole queue, below |
| `DELETE /api/jobs/ID` | Cancel, stop or clear. Yours, or with the settings right |
| `POST /api/jobs/ID/first` | Make it next. Needs the settings right |
| `GET /api/jobs/ID/log` | The engine's output, as text |

`GET /api/jobs` answers `now`, `paused`, `concurrent`, the lists `running`, `waiting` and `recent`,
`next_in` (when a request sent now would start) and `times` (seconds a run
of each kind took here, at 12 steps). Every entry has `id, name, by, mine, state, detail, steps,
color, views, created, started, finished, error, model`. Running ones add `progress` (0 to 1),
`stage`, `elapsed`, `left`. Waiting ones add `position`, `starts_in`, `ready_in`, in seconds. The
times are missing until a similar model has been made once.

## Finished models

| Request | |
|---|---|
| `GET /api/models?q=&filter=&sort=&page=&per=` | `filter`: `color`, `plain`, `tight`. `sort`: `new`, `name`, `size`. Answers `items, total, page, pages` |
| `POST /api/models?name=NAME` | Add an STL; the body is the file |
| `GET /api/models/ID` | Title, size in mm, volume in cm3, triangles, pieces, `watertight`, and the settings it was made with |
| `GET /api/models/ID/stl`, `/obj`, `/glb`, `/thumb`, `/source` | Files. `?download` names the file; `?v=VERSION` lets browsers keep it |
| `POST /api/models/ID/print` | `{"print.size": "50", "print.base": "round"}` writes the STL again without the engine |
| `POST /api/models/ID/rename` | `{"title": "New name"}` |
| `DELETE /api/models/ID` | Moves it to `.trash` in the finished models folder |

## Server and settings

`GET /api/info` tells what is missing (`faults`), whether color and high detail are installed,
page preferences, whether there is a password and whether you have the right. `GET /api/weights`
lists the AI model's files: types, sizes, links, which are installed (`ready`) and in use (`used`).
`GET /api/jobs` says in `ai` which type is in use, whether it works, and which are complete.
`POST /api/weights` with `{"use": "f16"}` changes to a type that is on the server, from the next model on. `/api/settings` and
below is INIx: see `external/INIx/docs/SCHEMA.md`.
