// 10.3.3, 28.16. Ruling, 10.3.3 can be read as delaying every change: a net delay is
// inertial. A short pulse is dropped also when its end has the shorter delay; keeping both
// changes would leave the net at 1 while its driver is 0.
module top;
  logic a = 0;
  wire #(10, 2) w;
  assign w = a;
  initial begin
    #100 a = 1;       // rise due at 110, the fall would land at 107
    #5 a = 0;
    #15 $display("%0d pulse: %b", $time, w);
    $finish;
  end
endmodule
