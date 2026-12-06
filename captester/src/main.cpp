#include <Arduino.h>
#include <LCD.h>

// Resistor waarden:
// Ra1: 22K
// Ra2: 220

// Rb1:39k
// Rb2:394 

// deltaC1: 57.72E-12 + 144.3E-9 T
// deltaC1: 5.772E-9 + 14.431E-6 T 


#define USER_LED_PIN  9 

#define SW2_PIN       4
#define SW1_PIN       3

#define OSC_IN_PIN    2
#define RANGE_SEL_PIN 7

#define MCP_RESET_PIN 8

const float DC_NF_A = 58.72e-12f;   // nF-bereik//NOG AAN TE PASSEN NAAR DE JUISTE WAARDEN
const float DC_NF_B = 88.023e-9f;
const float DC_UF_A = 58.72e-12f;   // µF-bereik
const float DC_UF_B = 880.23e-12f;

LCD lcd(MCP_RESET_PIN);

//update volatile toegevoegd! -> nodig voor in int te werken, anders wordt de waarde van prevOscInt niet correct bijgehouden in de ISR
volatile unsigned long prevOscInt = 0;
volatile unsigned long oscPeriod;

typedef enum ranges{
  range_nF,
  range_uF,
  outOfRange,
  noCap
} Range_t;

Range_t range = range_nF;
bool autoRange = true;
volatile bool oscOff = false;

unsigned long updatePeriod = 1000;
unsigned long prevUpdate;
int startupCounter = 10;

// set oscillator range
void setRange(Range_t r){//update: Switched Low with High
  //High -> RA1 + RB1 -> 100kohm higher value to get to nano-range
  //Low -> RA2 + RB2 -> 1kohm lower value to get to micro-range
  range = r;
  switch (range){
    case noCap:{
      digitalWrite(RANGE_SEL_PIN, HIGH);//LOW -> HIGH
    } break;

    case range_nF:{
      digitalWrite(RANGE_SEL_PIN, HIGH);
    } break;

    case range_uF:{
      digitalWrite(RANGE_SEL_PIN, LOW);//HIGH -> LOW
    } break;
    
    case outOfRange:{
      digitalWrite(RANGE_SEL_PIN, LOW);
    } break;

    default:{
    } break;
  }
}

// function to compute the capacity from the oscillation period
float compute_c(){
  Serial.println(oscPeriod);
  float c = 1.443*oscPeriod;
  //update: added range == outOfRange to the if statement, because both range_uF and outOfRange where cause RANGE_SEL_PIN to be set HIGH, so the same value of R1 + 2R2 is used.
  if(range == range_uF || range == outOfRange){
    c /= 1000;
    //c = 1.443*T/(RA2 + 2*RB2) = 1.443*T[us] / 1k [ohm] = 1.443*T/1000 [uF]
  }
  else{
    c /= 100;
    //c = 1.443*T/(RA1 + 2*RB1) = 1.443 * T[us] / 100 [kOhm] = 1.443*T/100 [nF]
  }

  if(autoRange){
    switch (range){

      case noCap:{
        if(c > 1) setRange(range_nF);
      }

      case range_nF:{
        if(c < 1) setRange(noCap);
        if(c >= 1000){
          setRange(range_uF);
          c /= 1000;
        }
      } break;

      case range_uF:{
        if(c < 1) {
          setRange(range_nF);
          c *= 1000;
          if(c < 1) setRange(noCap);
        }
        else{
          if(c >= 200) setRange(outOfRange);
        }
      } break;
      
      case outOfRange:{
        if(c < 200) setRange(range_uF);
        if(c < 1) {
          setRange(range_nF);
          c *= 1000;
          if(c < 1) setRange(noCap);
        }
      } break;
    }
  }
  else{
    setRange(range_nF);
  }

#ifdef DEBUG
  Serial.print("range: ");
  switch (range){
    case noCap:{
      Serial.println(F("No cap"));
    } break;
    case range_nF:{
      Serial.println(F("nF"));
    } break;
    case range_uF:{
      Serial.println(F("µF"));
    } break;
    case outOfRange:{
      Serial.println(F("out of range"));
    } break;
    default:{
    } break;
  }
#endif
  return c;
}

void serialPrintC(float c){
  switch (range){
    case noCap:{
      Serial.println("No cap");
    } break;

    case range_nF:{
      Serial.print(c);
      Serial.println(" nF");
    } break;

    case range_uF:{
      Serial.print(c);
      Serial.println(" µF");
    } break;
    
    case outOfRange:{
      Serial.println("Out of range");
    } break;

    default:{
    } break;
  }
}

// oscillator interrupt isr
void osc_int(void){
  noInterrupts();
  EIFR = bit(INTF0);     //clear interrupt flag
  unsigned long now = micros();//update: Micros is not fast enough! -> TODO
  oscPeriod = (unsigned long) now - prevOscInt;
  prevOscInt = now;
  if(oscPeriod<20){
    oscOff = true;
    detachInterrupt(digitalPinToInterrupt(OSC_IN_PIN));
  }
  else{
    interrupts();
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println(F("Setup..."));

  // IO setup
  pinMode(SW1_PIN, INPUT);
  pinMode(SW2_PIN, INPUT);
  pinMode(USER_LED_PIN, OUTPUT);
  digitalWrite(USER_LED_PIN, HIGH);

  // display setup
  lcd.begin();
  lcd.setBacklight(true);

  // oscillator setup
  prevOscInt = micros();
  pinMode(OSC_IN_PIN, INPUT);
//update verwijderd attachInterrupt(digitalPinToInterrupt(OSC_IN_PIN), &osc_int, RISING);


  pinMode(RANGE_SEL_PIN, OUTPUT);
  setRange(range_uF);

  pinMode(SW2_PIN, INPUT);

  lcd.write("Starting ", 0, 0);

  prevUpdate = millis();      

  compute_c();
  while((startupCounter--) > 0){
    lcd.write(".");
    float c = compute_c();
    if(c > 1){
      startupCounter = 0;
      Serial.print("break: ");
      Serial.println(c);
    }
    EIFR = bit(INTF0);
    attachInterrupt(digitalPinToInterrupt(OSC_IN_PIN), &osc_int, RISING);
    interrupts();
    oscOff = false;
    delay(1000);
  }


  digitalWrite(USER_LED_PIN, LOW);
  Serial.println(F("Done"));
}

void loop() {
  // update display every "updatePeriod" ms
  unsigned long now = millis();
  if(now > prevUpdate + updatePeriod){
    prevUpdate = now;

    float c = compute_c();
    serialPrintC(c);

    noInterrupts();
    unsigned long p = oscPeriod;
    interrupts();
    float T = p * 1e-6f;                       // seconden

    char num[12], dnum[12];
    char line1[17], line2[17];

    switch (range) {
      case range_nF: {
        float dC = (DC_NF_A + DC_NF_B * T) * 1e9f;   // naar nF
        dtostrf(c, 1, 2, num);
        dtostrf(dC, 1, 2, dnum);
        snprintf(line1, sizeof(line1), "%s nF", num);
        snprintf(line2, sizeof(line2), "[+-%s nF]", dnum);
      } break;

      case range_uF: {
        float dC = (DC_UF_A + DC_UF_B * T) * 1e6f;   // naar µF
        dtostrf(c, 1, 2, num);
        dtostrf(dC, 1, 3, dnum);
        snprintf(line1, sizeof(line1), "%s uF", num);
        snprintf(line2, sizeof(line2), "[+-%s uF]", dnum);
      } break;

      case outOfRange:
        snprintf(line1, sizeof(line1), "Out of range");
        line2[0] = '\0';
        break;

      default: // noCap
        snprintf(line1, sizeof(line1), "No cap");
        line2[0] = '\0';
        break;
    }

    lcd.clear();
    lcd.write(line1, 0, 0);
    if (line2[0]) lcd.write(line2, 1, 0);
  }

  // oscillator interrupts turned of because when no cap is present, osc freq. is to high
  if(oscOff){
      oscOff = false;
      Serial.println("osc off");
      char msg[] = "Insert capacitor";
      lcd.clear();
      lcd.write(msg, 0, 0);

      // let's try again
      delay(1000);
      EIFR = bit(INTF0);
      attachInterrupt(digitalPinToInterrupt(OSC_IN_PIN), &osc_int, RISING);
      interrupts();
      prevOscInt = micros()-100;
  }

  if(digitalRead(SW2_PIN) == LOW){
    if(lcd.getBacklight()) lcd.setBacklight(false);
    else lcd.setBacklight(true);
    delay(500);
  }
}
