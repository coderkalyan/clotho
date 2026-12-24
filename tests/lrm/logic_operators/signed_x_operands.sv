// 11.8.4, 11.4.5, 11.4.8 to 11.4.11, by a ruling: only the arithmetic operators turn
// a signed operand with an x bit into all x. The others keep their own bit rules.
module t;
  logic signed [3:0] s = 4'sb1x00, sx = 4'sbx010;
  logic signed [3:0] mask = 4'sb1010, zero = 4'sb0000, eight = 4'sb1000;
  logic one = 1'b1, cx = 1'bx;
  initial begin
    $display("1x00 & 1010: %b", s & mask);
    $display("~1x00: %b", ~s);
    $display("|1x00: %b", |s);
    $display("1x00 >>> 1: %b", s >>> 1);
    $display("x010 >>> 1: %b", sx >>> 1);
    $display("1 ? 1x00 : 0000: %b", one ? s : zero);
    $display("x ? 1x00 : 1000: %b", cx ? s : eight);
    $display("1x00 == 0000: %b", s == zero);
  end
endmodule
