// 10.3.3, 28.16, 6.6.7. Ruling, 10.3.3 can be read as delaying every change: a net delay
// is inertial, bit by bit. A pulse shorter than the delay is dropped.
module top;
  logic b = 0;
  logic [80:0] c = 0;
  wire #10 u;
  wire [80:0] #5 v;
  assign u = b;
  assign v = c;
  always @(u) if ($time >= 100) $display("%0d after a pulse: %b", $time, u);
  always @(v) if ($time >= 100)
    $display("%0d vector: bit 80=%b bit 0=%b", $time, v[80], v[0]);
  initial begin
    #140 b = 1;       // dropped
    #4 b = 0;
    #3 b = 1;         // gets its full delay
    #53 c[80] = 1;    // dropped
    #2 c[0] = 1;      // not disturbed by the other bit
    #1 c[80] = 0;
    #20 $finish;
  end
endmodule
