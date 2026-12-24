// repeat takes an event control, not a delay.
module t;
  int a, b;
  initial a = repeat (3) #5 b;
endmodule
