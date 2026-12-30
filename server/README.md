# Backend Server

FastAPI backend for the Accident Detection System. Receives accident reports
from the ESP32, finds the nearest registered hospital, stores an alert in
SQLite, and sends an SMS via Twilio.

## Setup

```bash
cd server
python -m venv venv
# Windows
venv\Scripts\activate
# macOS/Linux
source venv/bin/activate

pip install -r requirements.txt
cp .env.example .env    # fill in your values
Run
bash
python -m uvicorn main:app --host 0.0.0.0 --port 8000
API docs (admin-protected): http://localhost:8000/docs

Health check: http://localhost:8000/

Endpoints
Method	Path	Auth	Description
GET	/	none	Health check
POST	/api/accident	X-API-Key	Receive accident from ESP32
GET	/api/hospitals	Basic	List hospitals
POST	/api/hospitals	Basic	Add hospital
PUT	/api/hospitals/{id}	Basic	Update hospital
DELETE	/api/hospitals/{id}	Basic	Delete hospital
GET	/api/alerts	Basic	List emergency alerts
Environment variables
See .env.example. Never commit .env.

Database
SQLite (hospitals.db) is created automatically on first run. Tables:

hospitals — hospital registry (name, lat, lon, phone)

emergency_alerts — received accident reports