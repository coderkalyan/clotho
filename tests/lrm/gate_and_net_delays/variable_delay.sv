// 28.16.1, 10.3.3 d. Ruling, 37.3.4 speaks of constants: the delay of a gate or net can be
// a variable. It is read when a change is scheduled; a later change of the variable moves
// nothing.
module top;
  int dly = 5;
  logic a = 0, b = 0;
  wire y;
  wire #(dly) w;
  buf #(dly) g(y, a);
  assign w = b;
  always @(y) if ($time >= 100) $display("%0d gate: %b", $time, y);
  always @(w) if ($time >= 100) $display("%0d net: %b", $time, w);
  initial begin
    #100 a = 1;
    #2 dly = 50;
    #8 a = 0;
    #80 dly = 5;
    #10 b = 1;
    #2 dly = 50;
    #8 b = 0;
    #80 $finish;
  end
endmodule
