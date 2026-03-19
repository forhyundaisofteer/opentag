# OpenTag

ESP32 보드에 OpenTag 펌웨어를 올리면, Apple AirTag처럼 Bluetooth 기반으로 위치 추적을 할 수 있습니다.

### 시연 영상

| 영상 | 링크 |
|------|------|
| [![펌웨어 설치](https://img.youtube.com/vi/STZJIw898H4/0.jpg)](https://youtube.com/shorts/STZJIw898H4) | [펌웨어 설치 과정](https://youtube.com/shorts/STZJIw898H4) |
| [![위치 추적](https://img.youtube.com/vi/-q2eWi_Zka8/0.jpg)](https://youtu.be/-q2eWi_Zka8) | [위치 추적 결과](https://youtu.be/-q2eWi_Zka8) |

### 작동 원리

1. ESP32가 BLE 신호를 송출
2. 주변 iPhone들이 이 신호를 수신
3. iPhone이 Apple 서버에 암호화된 위치가 저장
4. macless-haystack 도구에서 ESP32의 위치 확인 


### 필요한 하드웨어 
- ESP32 보드
- USB 케이블 

### 1단계: 펌웨어 + 키 설치 (웹 플래셔)

코드를 빌드할 필요 없이, 브라우저에서 펌웨어와 암호키를 한 번에 설치할 수 있습니다.

```bash
# 로컬 웹 서버 실행
cd docs
python3 -m http.server
```

1. ESP32를 USB로 컴퓨터에 연결합니다.
2. Chrome에서 `http://localhost:8000`을 엽니다.
3. 펌웨어 설치 버튼을 클릭합니다. P-224 키 100개가 자동 생성됩니다.
4. ESP32에 플래시 버튼을 클릭합니다.
5. 시리얼 포트에서 CP2102 USB to UART와 비슷한 이름을 가진 포트를 선택합니다.
6. 플래시 완료 후 devices.json 다운로드 버튼을 클릭하여 키 파일을 저장합니다.

### 2단계: macless-haystack 서버 세팅

```bash
# Docker 네트워크 생성
docker network create mh-network

# Anisette 서버 (Apple 인증 대행)
docker run -d --restart always \
  --name anisette \
  --network mh-network \
  -p 6969:6969 \
  -v anisette-v3_data:/home/Alcoholic/.config/anisette-v3 \
  dadoum/anisette-v3-server

# macless-haystack 서버 (최초 실행 시 대화형 모드 — Apple ID 로그인 필요)
docker run -it --restart unless-stopped \
  --name macless-haystack \
  --network mh-network \
  -p 6176:6176 \
  -v mh_data:/app/endpoint/data \
  christld/macless-haystack
```

최초 실행시 Apple ID와 SMS 2FA 코드 입력이 필요합니다. 이후 재시작 시에는 자동 로그인됩니다.

### 3단계: 키 등록 및 위치 확인

1. 브라우저에서 [macless-haystack 프론트엔드](https://dchristl.github.io/macless-haystack/)를 엽니다.
2. 1단계에서 다운로드한 `devices.json`을 import합니다.
3. ESP32를 전원에 연결해둡니다 (USB 또는 배터리).
4. 15분 정도 기다립니다 (주변 iPhone이 신호를 중계해야 합니다).
5. 지도에서 ESP32 위치가 표시됩니다.

---

## 기술 세부사항

ESP32는 60초를 한 사이클로, 아래 과정을 무한 반복합니다.

**1. 키 선택 (어떤 신호를 보낼지 결정)**

ESP32 안에는 미리 구워넣은 P-224 공개키 100개가 저장되어 있습니다. 15분마다 다음 키로 교체합니다. 같은 키를 계속 쓰면 누군가 이동 경로를 추적할 수 있기 때문입니다.

키는 ESP32의 NVS(비휘발성 저장소)에 저장되어 있고, 현재 몇 번째 키를 쓰고 있는지는 RTC 메모리(잠들어도 안 지워지는 메모리)에 기억해둡니다.

**2. BLE 광고 (2초간 신호 송출)**

선택한 공개키를 Apple Find My 프로토콜 형식에 맞춰 BLE 신호로 송출합니다. 주변 아이폰은 이 신호를 AirTag와 구분하지 못합니다.

**3. 딥슬립 (58초간 잠자기)**

신호를 보낸 뒤 ESP32는 딥슬립 모드에 들어갑니다. 이 상태에서는 전류가 ~10µA까지 떨어져서 배터리로 오래 버틸 수 있습니다.

딥슬립이 끝나면 칩이 완전히 리셋되어 처음부터 다시 시작합니다. 단, RTC 메모리는 유지되므로 "지금 몇 번째 사이클인지, 어떤 키를 쓰고 있는지"는 기억합니다.

