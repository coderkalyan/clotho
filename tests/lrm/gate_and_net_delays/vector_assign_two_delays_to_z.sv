// 10.3.3, 28.16. Ruling, 10.3.3 refers to 28.16 only for scalars: with two delays the
// turn-off delay of a vector is the lesser of them.
module top;
  logic [3:0] a = 4'b1111, b = 4'b1111;
  wire [3:0] p, q;
  assign #(9, 4) p = a;
  assign #(4, 9) q = b;
  always @(p) if ($time >= 100) $display("%0d p=%b", $time, p);
  always @(q) if ($time >= 100) $display("%0d q=%b", $time, q);
  initial begin
    #100 a = 4'bzzzz;
    #20 b = 4'bzzzz;
    #20 $finish;
  end
endmodule
