#include <MD_MAX72xx.h>
#include <SPI.h>

// --- 硬體與腳位定義 ---
#define MAX_DEVICES 4   // 使用 4 個 8x8 點矩陣模組 (組成 32x8 顯示區域)
#define CLK_PIN     11  // 時脈腳位
#define DATA_PIN    12  // 資料腳位
#define CS_PIN      10  // 片選腳位
#define BUTTON_PIN  2   // 遊戲按鈕 (接腳 2 並使用內建上拉電阻)

// 初始化矩陣，使用 FC16_HW 常見的模組類型
MD_MAX72XX matrix = MD_MAX72XX(MD_MAX72XX::FC16_HW, DATA_PIN, CLK_PIN, CS_PIN, MAX_DEVICES);

// --- 遊戲尺寸設定 ---
#define WIDTH  8        // 遊戲畫面寬度
#define HEIGHT 24       // 遊戲操作高度 (佔用 3 個模組)
#define SCORE_ZONE_START 24 // 分數顯示起始位置 (最後一個模組)

// 3x5 微型數字字體定義 (用於顯示 0-9)
const uint8_t tinyFont[10][3] = {
  {0x1F, 0x11, 0x1F}, // 0
  {0x00, 0x1F, 0x00}, // 1
  {0x1D, 0x15, 0x17}, // 2
  {0x1F, 0x15, 0x15}, // 3
  {0x1F, 0x04, 0x1C}, // 4
  {0x17, 0x15, 0x1D}, // 5
  {0x17, 0x15, 0x1F}, // 6
  {0x1F, 0x10, 0x10}, // 7
  {0x1F, 0x15, 0x1F}, // 8
  {0x1F, 0x15, 0x1D}  // 9
};

// --- 遊戲變數 ---
int score1 = 0;             // 當前分數
int blockPos = 0;           // 當前活動方塊的水平位置 (X 軸)
int BLOCK_WIDTH = 4;        // 方塊當前寬度 (會隨對齊失敗而縮小)
int blockRow = 0;           // 方塊當前的行數 (Y 軸)
bool blockMoving = true;    // 方塊是否正在左右移動
int stack[HEIGHT][WIDTH];   // 儲存已固定方塊的 2D 陣列 (1 為有方塊，0 為空)
bool gameOver = false;      // 遊戲結束狀態
unsigned long lastMove = 0; // 記錄上一次方塊移動的時間 (控制速度)
int moveDelay = 200;        // 方塊移動間隔時間 (越小越快)
bool moveRight = true;      // 移動方向控制
const bool ROTATE_DISPLAY = true; // 是否旋轉顯示 (針對 FC16 模組方向調整)

void setup() {
  Serial.begin(9600);
  matrix.begin();           
  matrix.clear();           
  pinMode(BUTTON_PIN, INPUT_PULLUP); // 初始化按鈕為輸入上拉
  randomSeed(analogRead(A0));        // 使用亂數種子讓每次遊戲隨機性不同
  resetGame();
}

// 在最後一個矩陣模組上繪製兩位數分數
void drawScore(int score) {
  int tens = (score / 10) % 10;
  int ones = score % 10;
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 5; j++) {
      // 繪製十位數 (左側)
      if (bitRead(tinyFont[tens][i], j)) matrix.setPoint(i + 4, SCORE_ZONE_START + j + 1, true); 
      // 繪製個位數 (右側)
      if (bitRead(tinyFont[ones][i], j)) matrix.setPoint(i, SCORE_ZONE_START + j + 1, true);
    }
  }
}

// 【刷新靜態層】
// 重新繪製已經固定在下方的方塊和分數，避免活動方塊移動時導致背景閃爍
void refreshStaticLayers() {
  matrix.clear();
  drawScore(score1);
  for (int row = 0; row < HEIGHT; row++) {
    for (int col = 0; col < WIDTH; col++) {
      if (stack[row][col]) {
        // 根據 ROTATE_DISPLAY 決定座標映射
        ROTATE_DISPLAY ? matrix.setPoint(col, row, true) : matrix.setPoint(row, col, true);
      }
    }
  }
}

// 重置所有遊戲參數
void resetGame() {
  BLOCK_WIDTH = 4;
  for (int row = 0; row < HEIGHT; row++) {
    for (int col = 0; col < WIDTH; col++) stack[row][col] = 0;
  }
  score1 = 0;
  blockRow = 0;
  blockPos = random(0, WIDTH - BLOCK_WIDTH + 1);
  gameOver = false;
  blockMoving = true;
  moveDelay = 200;
  moveRight = true;
  refreshStaticLayers(); 
}

// 【方塊下放偵測】當按下按鈕時觸發
void dropBlock() {
  blockMoving = false;
  int currentLayerCount = 0; // 本層成功對齊的數量
  int prevRow = blockRow - 1;

  // 1. 判斷與下一層的對齊情況
  for (int col = blockPos; col < blockPos + BLOCK_WIDTH; col++) {
    // 如果是第一層 (row=0) 或 下方有方塊支撐，則該點保留
    if (blockRow == 0 || stack[prevRow][col] == 1) {
      stack[blockRow][col] = 1;
      currentLayerCount++;
    }
  }

  // 2. 失敗判斷：如果完全沒對齊，則遊戲結束
  if (currentLayerCount == 0) {
    gameOver = true;
    return;
  }

  // 3. 成功更新：增加分數並縮小方塊寬度
  score1++;
  BLOCK_WIDTH = currentLayerCount;

  // 4. 【動態平移邏輯】當疊到最高點 (23列) 時
  if (blockRow == 23) {
    // 將最後 8 行的內容搬到最下方 0-7 行，實現畫面滾動效果
    for (int r = 0; r < 8; r++) {
      for (int c = 0; c < WIDTH; c++) {
        stack[r][c] = stack[r + 16][c];
      }
    }
    // 清空上方區域以便繼續遊戲
    for (int r = 8; r < HEIGHT; r++) {
      for (int c = 0; c < WIDTH; c++) {
        stack[r][c] = 0;
      }
    }
    blockRow = 8; // 方塊從中間高度繼續往下疊
    Serial.println(F("平移：從第 8 行繼續。"));
  } else {
    blockRow++; // 下移一行
  }

  // 5. 更新固定層畫面
  refreshStaticLayers();

  // 6. 準備下一塊活動方塊
  blockPos = random(0, WIDTH - BLOCK_WIDTH + 1);
  moveDelay = max(40, moveDelay - 8); // 隨著分數增加，移動速度越來越快 (最快 40ms)
  blockMoving = true;
}

void loop() {
  // --- 遊戲結束處理 ---
  if (gameOver) {
    static unsigned long lastFlash = 0;
    static bool flashState = true;
    // 讓螢幕閃爍提示結束
    if (millis() - lastFlash > 500) {
      flashState = !flashState;
      if (flashState) refreshStaticLayers();
      else matrix.clear();
      lastFlash = millis();
    }
    // 按下按鈕重新開始
    if (digitalRead(BUTTON_PIN) == LOW) {
      delay(50);
      resetGame();
      while (digitalRead(BUTTON_PIN) == LOW); // 等待按鈕放開
    }
    return;
  }

  // --- 方塊移動邏輯 ---
  if (blockMoving && millis() - lastMove >= moveDelay) {
    // 1. 暫停畫面更新緩衝，避免閃爍
    matrix.control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);

    // 2. 擦除方塊目前行
    for (int col = 0; col < WIDTH; col++) {
      ROTATE_DISPLAY ? matrix.setPoint(col, blockRow, false) : matrix.setPoint(blockRow, col, false);
    }

    // 3. 更新水平位置
    blockPos += moveRight ? 1 : -1;
    if (blockPos <= 0) { blockPos = 0; moveRight = true; } // 撞左邊彈回
    else if (blockPos >= WIDTH - BLOCK_WIDTH) { blockPos = WIDTH - BLOCK_WIDTH; moveRight = false; } // 撞右邊彈回

    // 4. 在新位置繪製方塊
    for (int col = blockPos; col < blockPos + BLOCK_WIDTH; col++) {
      ROTATE_DISPLAY ? matrix.setPoint(col, blockRow, true) : matrix.setPoint(blockRow, col, true);
    }

    // 5. 統一推送到點矩陣更新，確保移動流暢
    matrix.control(MD_MAX72XX::UPDATE, MD_MAX72XX::ON);

    lastMove = millis();
  }

  // --- 按鈕偵測 (下放方塊) ---
  if (digitalRead(BUTTON_PIN) == LOW) {
    delay(30); // 去彈跳
    if (digitalRead(BUTTON_PIN) == LOW) {
      dropBlock();
      while (digitalRead(BUTTON_PIN) == LOW); // 等待按鈕放開，避免連續觸發
    }
  }
}