// 11.4.8: if both operands are signed, the shorter is sign-extended and the
// result is signed; otherwise it is zero-extended and the result is unsigned.
module t;
  logic signed [3:0] s8 = 4'sb1000, s1 = 4'sb0001, zero = 4'sb0000;
  logic        [3:0] u8 = 4'b1000, u1 = 4'b0001;
  logic signed [7:0] sz = 8'sb00000000;
  logic        [7:0] uz = 8'b00000000;
  initial begin
    $display("signed | signed: %b", s8 | sz);
    $display("signed | unsigned: %b", s8 | uz);
    $display("(signed ^ signed) < 0: %b", (s8 ^ s1) < zero);
    $display("(unsigned ^ signed) < 0: %b", (u8 ^ s1) < zero);
    $display("(~signed) < 0: %b", (~s1) < zero);
    $display("(~unsigned) < 0: %b", (~u1) < zero);
  end
endmodule
