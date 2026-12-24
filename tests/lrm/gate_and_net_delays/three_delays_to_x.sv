// 28.16, Table 28-9: a change to x takes the smallest of the three delays, whichever it is.
module top;
  logic a = 0, b = 1, c = 0;
  wire p, q, r;
  bufif1 #(2, 5, 8) g1(p, a, 1'b1);
  bufif1 #(5, 2, 8) g2(q, b, 1'b1);
  bufif1 #(8, 5, 2) g3(r, c, 1'b1);
  always @(p) if ($time >= 100) $display("%0d p=%b", $time, p);
  always @(q) if ($time >= 100) $display("%0d q=%b", $time, q);
  always @(r) if ($time >= 100) $display("%0d r=%b", $time, r);
  initial begin
    #100 a = 1'bx;
    #20 b = 1'bx;
    #20 c = 1'bx;
    #20 $finish;
  end
endmodule
