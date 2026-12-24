// 28.16 with 10.3.3 a to d. Ruling, the LRM gives the steps only for assignments: gates
// are inertial too. A new output value replaces the one on its way, unless it is the same,
// and a return to the present output drops it.
module top;
  logic a = 0, b = 0, c = 0, d = 0, en = 1;
  wire p, q, r;
  buf #10 g1(p, a);
  or #10 g2(q, b, c);
  bufif1 #10 g3(r, d, en);
  always @(p) if ($time >= 100) $display("%0d after a pulse: %b", $time, p);
  always @(q) if ($time >= 100) $display("%0d same value: %b", $time, q);
  always @(r) if ($time >= 100) $display("%0d replaced value: %b", $time, r);
  initial begin
    #100 a = 1;       // dropped
    #4 a = 0;
    #3 a = 1;         // gets its full delay
    #33 b = 1;
    #5 c = 1;         // the output stays 1: due at 150 as before
    #35 d = 1;        // replaced by z
    #4 en = 0;
    #20 $finish;
  end
endmodule
