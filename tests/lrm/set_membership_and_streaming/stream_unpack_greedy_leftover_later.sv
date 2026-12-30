// Ruling on 11.4.14.4 with 11.4.14.3: the 32 bits after h would fill p, but t takes 8 of them and 24 do not.
module top;
  byte h, t;
  shortint p [$];
  initial {>>{h, p, t}} = 40'h0102030405;
endmodule
