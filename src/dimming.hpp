#pragma once
// RK3506G2: 40 kHz, PWM zero is reserved for blanking. At the minimum
// pulse width only the display controller's RGB transfer curve changes.
namespace dimming {
constexpr int pwm(int n){
    if(n<=4)return 1;
    if(n>=25)return 20+(n*235+50)/100;
    int x=n-4;
    return 1+x+(57*x*x+220)/441;
}
constexpr int white(int n){
    constexpr int levels[]={80,112,152,200};
    return n<4?levels[n]:255;
}
constexpr int percent(int raw,int peak){
    if(raw<=1){
        for(int n=0;n<4;n++)if(white(n)==peak)return n;
        return 4;
    }
    for(int n=4;n<100;n++)if(2*raw<=pwm(n)+pwm(n+1))return n;
    return 100;
}
constexpr bool valid(){
    for(int n=0;n<=100;n++){
        if(pwm(n)<1||pwm(n)>255||percent(pwm(n),white(n))!=n)return false;
        if(n&&(pwm(n)<pwm(n-1)||white(n)<white(n-1)))return false;
    }
    return pwm(100)==255;
}
static_assert(valid());
int currentWhite();
void setWhite(int peak);
}
