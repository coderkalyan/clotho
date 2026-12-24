// 28.16: a delay given as 0 is that transition's delay, not a missing one.
module top;
  logic a = 1, en = 1;
  wire p, q;
  buf #(4, 0) g1(p, a);
  bufif1 #(6, 4, 0) g2(q, 1'b1, en);
  always @(p) if ($time >= 100) $display("%0d p=%b", $time, p);
  always @(q) if ($time >= 100) $display("%0d q=%b", $time, q);
  initial begin
    #100 a = 0;
    #20 en = 0;
    #20 $finish;
  end
endmodule
