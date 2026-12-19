# Northstar Academy · Student Report Card Generator
## 🌐 Live Demo

Experience the Student Report Card Generator live:

[🚀 Launch Application](https://student-report-card-generator-uqz3.onrender.com/)

Hosted on Render using Docker.

Note: The application may take a minute to load initially due to free-tier cloud hosting.

A self-contained C++17 web application for student records, marks entry, weighted report cards, and school progress insights. The backend serves a vanilla HTML, CSS, and JavaScript frontend; no CDN, JavaScript package manager, or external font is used at runtime.

## Features

- Browser-based workspace with responsive layouts, keyboard-friendly controls, light/dark themes, inline validation, custom dialogs, notifications, and print-ready A4 reports.
- Student and teacher profiles, classes/sections, subjects, exams, attendance, marks, report generation, publication, teacher remarks, and CSV import/export.
- Weighted overall assessment using configured exam weightage; reports show subject details, percentage, grade, pass/fail, rank, attendance, and remarks.
- Grade scale and school profile administration; class and subject scoped teacher access; students can view only their own published reports.
- Dashboard with animated score cards, exam trend, pass/fail distribution, grade and subject charts, and top/bottom performers.
- Search and pagination for the student directory; CSV validation preview before importing.
- File-backed JSON collections with automatic first-run demo data, mutex-protected updates, temporary-file replacement, five rolling backups, and timestamped activity logs.
- Salted SHA-256 password hashes, expiring random session tokens, and a one-minute lock after five failed sign-ins.

## Architecture

```mermaid
classDiagram
    class Person {
      <<abstract>>
      -id: string
      -name: string
      +getRole()* string
      +describe() string
    }
    class Student
    class Teacher
    Person <|-- Student
    Person <|-- Teacher
    class Repository~T~ {
      <<interface>>
      +all() vector~T~
      +saveAll(records) void
    }
    class JsonFileRepository~T~
    Repository <|.. JsonFileRepository
    class DataStore
    class AuthService
    class ReportService
    class Routes
    class Logger
    class Config
    DataStore o-- Repository
    AuthService --> DataStore
    ReportService --> DataStore
    Routes --> AuthService
    Routes --> ReportService
    Routes --> DataStore
    Routes --> Config
    DataStore --> Logger
```

`Person` and `Repository<T>` provide abstractions; `Student` and `Teacher` inherit from `Person`, while `JsonFileRepository<T>` implements the repository interface. The `/api/me` profile path uses `std::unique_ptr<Person>` and virtual role/description calls. Model state is private and checked in constructors/setters.

## Folder structure

```text
.
├── .vscode/                 VS Code build/run tasks and debugger launch config
├── config.json              Port, school name, academic year
├── data/                    Auto-created JSON files and rolling backups
├── logs/                    Timestamped app.log
├── src/
│   ├── models/              Person, Student, Teacher, Subject, Grade, Exam, ReportCard
│   ├── repositories/        Repository<T> and JsonFileRepository<T>
│   ├── security/            Small SHA-256 implementation
│   ├── auth_service.*       Login, role permissions, expiring sessions
│   ├── data_store.*         JSON file storage, backups, sample data, audit
│   ├── report_service.*     Totals, weighted percentage, grades, results, ranks
│   ├── routes.*             REST API and static web hosting
│   ├── logger.*             Timestamped file logger
│   └── config.*             Runtime path and app configuration
├── tests/                   Small custom ReportService test runner
├── third_party/             httplib.h and json.hpp only
├── web/                     Vanilla HTML, CSS, and JavaScript interface
├── CMakeLists.txt
├── run.bat
└── make-zip.bat
```

## Windows setup (MSYS2 UCRT64)

Install MSYS2 UCRT64 with `g++`, `cmake`, and `mingw32-make` available in `C:\msys64\ucrt64\bin`. The two permitted header-only dependencies are included under `third_party/`; CMake stops with a clear error if either is missing.

From the project directory:

```powershell
cmake -S . -B build -G "MinGW Makefiles"
cmake --build build
.\build\student_report_card.exe
```

Open [http://localhost:8080](http://localhost:8080). The executable finds `web/` and `data/` from either the project root or its own `build/` directory. `run.bat` adds the UCRT64 tools to `PATH`, builds if the executable is missing, opens Edge in app mode after two seconds, then runs the server. `make-zip.bat` creates a project ZIP without `build/`.

The same CMake project supports Linux and macOS with a platform-appropriate generator:

```sh
cmake -S . -B build
cmake --build build
```

The server listens on `0.0.0.0`. It reads the `PORT` environment variable and falls back to `8080` when `PORT` is not set. A `port` in `config.json` is used only as the local configuration fallback.

Run the focused report calculation tests with:

```powershell
cmake --build build --target tests
```

## Render deployment through GitHub

The repository contains a multi-stage Dockerfile for deployment as a Render **Web Service**.

1. Push the project to a GitHub repository. Do not commit `.env`, `data/*.json`, logs, build output, private keys, or other credentials; the repository `.gitignore` and `.dockerignore` exclude them.
2. In Render, choose **New > Web Service**, connect the GitHub repository, and select **Docker** as the runtime.
3. Leave the Docker build context at the repository root and keep the default Dockerfile path (`Dockerfile`). Render supplies `PORT`; the application uses that value automatically.
4. Create the service. Render's health checks and browser requests will reach the container on the assigned port.

The Docker image copies only the executable, frontend, and configuration. Runtime JSON data and logs are created inside the container's `/app/data` and `/app/logs` directories. For production data that must survive redeploys or restarts, add a Render persistent disk mounted at `/app/data`. The app creates a demo dataset on first launch when `/app/data` has no existing `students.json`.

For local container testing:

```sh
docker build -t student-report-card .
docker run --rm -p 8080:8080 -e PORT=8080 student-report-card
```

Open [http://localhost:8080](http://localhost:8080). On Render, do not set `PORT` manually; Render provides it.

## Demo credentials

The demo data is generated on the first launch. Accounts use ID + password:

| Role / account | ID | Password |
|---|---|---|
| Administrator | `ADM-001` | `admin123` |
| Class Teacher · Grade 10-A | `TCH-1001` | `class123` |
| Class Teacher · Grade 10-B | `TCH-1002` | `class456` |
| Mathematics Teacher | `TCH-1003` | `subject1123` |
| English Teacher | `TCH-1004` | `subject2123` |
| Science Teacher | `TCH-1005` | `subject3123` |
| History Teacher | `TCH-1006` | `subject4123` |
| Computer Science Teacher | `TCH-1007` | `subject5123` |
| Geography Teacher | `TCH-1008` | `subject6123` |
| Student 01 | `STU-2001` | `student1123` |
| Student 02 | `STU-2002` | `student2123` |
| Student 03 | `STU-2003` | `student3123` |
| Student 04 | `STU-2004` | `student4123` |
| Student 05 | `STU-2005` | `student5123` |
| Student 06 | `STU-2006` | `student6123` |
| Student 07 | `STU-2007` | `student7123` |
| Student 08 | `STU-2008` | `student8123` |
| Student 09 | `STU-2009` | `student9123` |
| Student 10 | `STU-2010` | `student10123` |
| Student 11 | `STU-2011` | `student11123` |
| Student 12 | `STU-2012` | `student12123` |
| Student 13 | `STU-2013` | `student13123` |
| Student 14 | `STU-2014` | `student14123` |
| Student 15 | `STU-2015` | `student15123` |
| Student 16 | `STU-2016` | `student16123` |
| Student 17 | `STU-2017` | `student17123` |
| Student 18 | `STU-2018` | `student18123` |
| Student 19 | `STU-2019` | `student19123` |
| Student 20 | `STU-2020` | `student20123` |
| Student 21 | `STU-2021` | `student21123` |
| Student 22 | `STU-2022` | `student22123` |
| Student 23 | `STU-2023` | `student23123` |
| Student 24 | `STU-2024` | `student24123` |
| Student 25 | `STU-2025` | `student25123` |
| Student 26 | `STU-2026` | `student26123` |
| Student 27 | `STU-2027` | `student27123` |
| Student 28 | `STU-2028` | `student28123` |
| Student 29 | `STU-2029` | `student29123` |
| Student 30 | `STU-2030` | `student30123` |

The login page includes the same complete credential list. New student and teacher accounts start with `welcome123`; change those credentials before using the app beyond a local demo.

## API

All API responses use JSON except CSV export. Authenticated requests send `Authorization: Bearer <token>`. Errors use an appropriate HTTP status and `{"error":"..."}`. CORS is enabled for local browser clients.

| Method | Endpoint | Access / purpose |
|---|---|---|
| `POST` | `/api/login` | Sign in with ID and password; returns session token |
| `POST` | `/api/logout` | End current session |
| `GET` | `/api/me` | Current polymorphic user profile |
| `GET`, `POST` | `/api/students` | List/search; create student (admin or own-class teacher) |
| `PUT`, `DELETE` | `/api/students/:id` | Update or remove student in manageable class |
| `GET`, `POST` | `/api/subjects` | List and create subjects |
| `PUT`, `DELETE` | `/api/subjects/:subjectId` | Update or remove a subject (admin) |
| `GET`, `POST` | `/api/teachers` | List and create teacher profiles |
| `PUT`, `DELETE` | `/api/teachers/:teacherId` | Update or remove a teacher (admin) |
| `GET`, `POST`, `PUT`, `DELETE` | `/api/classes` | List, add, rename, or remove class sections |
| `GET`, `POST` | `/api/exams` | List and create weighted exams |
| `PUT`, `DELETE` | `/api/exams/:examId` | Update or remove an exam (admin) |
| `GET`, `PUT` | `/api/grades` | Read or replace the grading scale |
| `GET`, `POST`, `PUT` | `/api/marks` | Read and save marks with role/subject validation |
| `GET`, `POST` | `/api/attendance` | Read or update attendance (admin/class teacher) |
| `POST` | `/api/reports/generate` | Generate a student or class report for an exam or `overall` |
| `GET` | `/api/reports` | List role-visible reports |
| `GET` | `/api/reports/:studentId` | Read reports for a student; student accounts see published reports only |
| `POST` | `/api/reports/publish` | Publish/unpublish selected or class report cards |
| `PUT` | `/api/reports/remark` | Add or update a teacher remark |
| `GET` | `/api/dashboard/stats` | Role-scoped class and performance statistics |
| `GET` | `/api/audit` | Admin activity log |
| `GET`, `PUT` | `/api/settings` | Read/update school name and academic year |
| `POST` | `/api/import/students` | Validate CSV; set `commit:true` to import |
| `POST` | `/api/import/marks` | Validate marks CSV; set `commit:true` to import |
| `GET` | `/api/export/results.csv` | Export class results |

Student CSV columns: `studentId,name,rollNumber,className,dateOfBirth`. Marks CSV columns: `studentId,subjectId,examId,marksObtained`.

## Report rules

- Percentage is `sum(obtained marks) / sum(maximum marks) × 100`, rounded to two decimal places. Overall reports combine available exam percentages by exam weightage.
- A student fails if any subject's marks are below that subject's passing mark. A failed report has rank `-`.
- Passers are ranked within the same class and assessment using competition ranking: `1, 2, 2, 4`.
- Default grades: A+ 90–100, A 80–89.99, B+ 70–79.99, B 60–69.99, C 50–59.99, D 40–49.99, F 0–39.99.

## Data and local security notes

On first start, the app creates the JSON data files and seeds two classes, 30 students, six subjects, eight teachers, three exams, attendance, marks, and demo users. Each data change writes a temporary file, rotates five backups, and replaces the collection file. Malformed JSON is reported with the affected file path and logged instead of being silently reset.

The demo credentials are intentionally public and are suitable only for local testing or an isolated demo. Before a public deployment, sign in as the administrator and change the administrator password, then change every teacher and student password. Never commit password hashes, salts, `.env` files, private keys, runtime `data/*.json`, or logs. The Docker image does not copy runtime data files, so a fresh container starts from the seed dataset.
