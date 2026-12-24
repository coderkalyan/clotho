// 28.16, Table 28-9: with two delays, a change to x or to z takes the lesser of them,
// whichever it is.
module top;
  logic d1 = 0, en1 = 1, d2 = 1, en2 = 1;
  wire p, q;
  bufif1 #(7, 3) g1(p, d1, en1);
  bufif1 #(3, 7) g2(q, d2, en2);
  always @(p) if ($time >= 100) $display("%0d p=%b", $time, p);
  always @(q) if ($time >= 100) $display("%0d q=%b", $time, q);
  initial begin
    #100 d1 = 1'bx;
    #20 en1 = 0;
    #20 d2 = 1'bx;
    #20 en2 = 0;
    #20 $finish;
  end
endmodule
