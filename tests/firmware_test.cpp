// 直接包含真实固件，用模拟硬件验证状态变化；不替代实机测试。
#include <cassert>
#include <iostream>
#include "../sketch_nov9a2/sketch_nov9a2.ino"
void send(const std::string& s){SerialBT.input(s);loop();}
int main(){
 setup();
 assert(dutyCycle==0 && pwmOutput==0 && !displayReady && watchdogReady);
 SerialBT.client=true;loop();
 assert(dutyCycle==0);
 testTime=1234;send("CPU70.5\nGPU60\n");
 assert(dutyCycle==30 && recoveryArmed && SerialBT.begins==1);
 int ack=SerialBT.acks;
 send("CPUnan\nCPUinf\nCPU121\nCPU-1\nCPUabc\n");
 assert(SerialBT.acks==ack && cpuValue==70.5f);
 send("CPU"+std::string(80,'9')+"\nCPU60\n");
 assert(cpuValue==60 && dutyCycle>=23);
 send("CPU");send("65");send("\n");
 assert(cpuValue==65 && dutyCycle>0);
 send("CPU");testTime+=1001;send("99\n");assert(cpuValue==65);
 // 正常断联与长时间休眠不恢复蓝牙，也不让旧温度启动风扇。
 SerialBT.client=false;bluetoothEvent(ESP_SPP_CLOSE_EVT,nullptr);loop();
 assert(dutyCycle==0 && !recoveryArmed);
 testTime+=3600000;loop();assert(SerialBT.begins==1);
 SerialBT.client=true;loop();assert(dutyCycle==0);
 send("GPU80\n");assert(dutyCycle==100 && !cpuValid);
 // 毫秒计数回绕时，新数据仍有效。
 testTime=0xfffffff0u;send("CPU60\n");
 testTime=20;loop();assert(dutyCycle>0);
 // 两个传感器均过期则停转；连接状态无数据仅软恢复一次。
 testTime=lastDataTime+12000;loop();assert(dutyCycle==0);
 testTime=lastDataTime+60000;loop();assert(SerialBT.begins==2 && !recoveryArmed);
 SerialBT.client=true;testTime+=600000;loop();
 assert(SerialBT.begins==2 && dutyCycle==0);
 send("CPU60\n");assert(dutyCycle==30 && recoveryArmed);
 uint32_t cpuSample=cpuTime;
 testTime=cpuSample+11000;send("GPU50\n");
 testTime=cpuSample+12000;loop();assert(!cpuValid && gpuValid && dutyCycle>0);
 // 快速断开重连事件也必须清除旧温度和积压帧。
 SerialBT.input("CPU99\n");bluetoothEvent(ESP_SPP_CLOSE_EVT,nullptr);loop();
 assert(dutyCycle==0 && !cpuValid && !gpuValid);
 // 连续曲线不在 70 度跳速；计时限速保持浮点精度。
 assert(fabsf(quietDuty(70.1f)-quietDuty(70))<0.8f);
 assert(quietDuty(70)==40 && quietDuty(75)==75 && quietDuty(80)==100);
 send("CPU75\n");assert(dutyCycle==30);
 for(int i=0;i<10;++i){testTime+=100;loop();}
 assert(dutyCycle>=39 && dutyCycle<=41);
 send("CPU55\n");int before=dutyCycle;
 for(int i=0;i<10;++i){testTime+=100;loop();}
 assert(before-dutyCycle>=2 && before-dutyCycle<=4);
 send("CPU80\n");assert(dutyCycle==100);
 SerialBT.client=false;loop();assert(dutyCycle==0 && rampDuty==0);
 // 关屏 3、2、1：倒计时期间风扇一直为零；新数据能立即取消。
 displayReady=true;SerialBT.client=true;send("CPU65\n");
SerialBT.client=false;loop();assert(countdownActive && dutyCycle==0 && display.lastNumber==3 && display.textSize==8);
 uint32_t start=countdownStartTime;
 testTime=start+1000;loop();assert(display.lastNumber==2 && dutyCycle==0);
 testTime=start+2000;loop();assert(display.lastNumber==1 && dutyCycle==0);
 testTime=start+3000;loop();assert(!countdownActive && !displayOn);
 testTime+=60000;loop();assert(!countdownActive && !displayOn);
 SerialBT.client=true;send("CPU65\n");
 testTime=lastDataTime+12000;loop();assert(countdownActive && dutyCycle==0);
 send("GPU60\n");assert(!countdownActive && displayOn && display.textSize==1);
 // 倒计时也支持 millis 回绕。
 testTime=0xfffffff0u;SerialBT.client=false;loop();
 testTime=uint32_t(countdownStartTime+2000);loop();assert(display.lastNumber==1);
 testTime=uint32_t(countdownStartTime+3000);loop();assert(!displayOn);
 assert(feeds>0);
 // 独立心跳不能充当有效温度，空闲和温度过期仍遵循原风扇逻辑。
 displayReady=false;SerialBT.client=true;
 send("PING:12345\n");
 assert(SerialBT.lastReply=="PONG:12345" && dutyCycle==0 && !dataValid);
 int begins=SerialBT.begins;
 for(int i=0;i<40;++i){testTime+=2000;send("PING:42\n");}
 assert(SerialBT.begins==begins && dutyCycle==0 && !cpuValid && !gpuValid);
 send("CPU80\n");assert(dutyCycle==100);
 uint32_t sampled=cpuTime;
 testTime=sampled+12000;send("PING:43\n");
 assert(dutyCycle==0 && !cpuValid && SerialBT.lastReply=="PONG:43");
 ack=SerialBT.acks;send("PING:x\nPING:\n");assert(SerialBT.acks==ack);
 // 心跳计时同样允许 millis 回绕。
 testTime=0xfffffff0u;send("PING:99\n");testTime=20;loop();
 assert(SerialBT.begins==begins && dutyCycle==0);
 // 睡眠报文不能替代温度；新鲜温度到位后渐降至低速档。
 send("MODE:SLEEP\n");
 assert(SerialBT.lastReply=="FAN:WAIT:0");
 send("CPU70\nGPU60\nMODE:SLEEP\n");
 assert(dutyCycle==startupDutyPercent && strcmp(fanMode,"SLEEP")==0);
 for(int i=0;i<95;++i) {
   testTime+=100;
   if(i%20==0) send("CPU70\nGPU60\nMODE:SLEEP\n");
   else loop();
 }
 assert(dutyCycle==sleepDutyPercent);
 send("CPU80\nMODE:SLEEP\n");
 assert(strcmp(fanMode,"SLEEP")==0);
 send("CPU80.1\nMODE:SLEEP\n");
 assert(dutyCycle==100 && SerialBT.lastReply=="FAN:PROTECT:100");
 send("CPU77\nGPU76\nMODE:SLEEP\n");
 assert(thermalOverride && strcmp(fanMode,"PROTECT")==0);
 send("CPU74\nGPU75\nMODE:SLEEP\n");
 assert(thermalOverride && strcmp(fanMode,"PROTECT")==0);
 send("GPU74.9\nMODE:SLEEP\n");
 assert(!thermalOverride && strcmp(fanMode,"SLEEP")==0);
 // 固定低速档不受高温触发，切回正常档时热保护立即生效。
 send("CPU98\nGPU86\nMODE:QUIET\n");
 for(int i=0;i<300;++i) {
   testTime+=100;
   if(i%20==0) send("CPU98\nGPU86\nMODE:QUIET\n");
   else loop();
 }
 assert(dutyCycle==sleepDutyPercent && strcmp(fanMode,"SLEEP")==0);
 send("MODE:AUTO\n");assert(dutyCycle==100);
 send("CPU70\nMODE:AUTO\n");
 assert(strcmp(fanMode,"AUTO")==0 && fanPolicy==FanPolicy::Normal);
 send("MODE:SLEEP\n");
 testTime=lastModeTime+modeTimeoutMs;loop();
 assert(fanPolicy==FanPolicy::Normal && strcmp(fanMode,"AUTO")==0);
 // 夜间缺失任一路测温时回到温控，快速重连不继承睡眠指令。
 testTime=gpuTime+dataTimeoutMs;send("CPU70\nMODE:SLEEP\n");
 assert(!gpuValid && strcmp(fanMode,"PROTECT")==0);
 bluetoothEvent(ESP_SPP_CLOSE_EVT,nullptr);loop();
 assert(fanPolicy==FanPolicy::Normal && dutyCycle==0);
 std::cout<<"PASS: startup, parsing, reconnect, sleep, rollover, expiry, one-shot recovery, OLED failure\n";
}
