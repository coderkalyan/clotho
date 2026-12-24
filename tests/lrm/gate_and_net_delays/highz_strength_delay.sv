// 28.3.2, Table 28-9: a gate with highz1 outputs z in place of 1, so its delay is that of a
// change to z, not the rise delay.
module top;
  logic a = 0, b = 0;
  wire p, q;
  buf (highz1, strong0) #(7, 3) g1(p, a);
  bufif1 (highz1, strong0) #(7, 4, 9) g2(q, b, 1'b1);
  always @(p) if ($time >= 100) $display("%0d two delays: %b", $time, p);
  always @(q) if ($time >= 100) $display("%0d three delays: %b", $time, q);
  initial begin
    #100 a = 1;
    #20 b = 1;
    #20 $finish;
  end
endmodule
