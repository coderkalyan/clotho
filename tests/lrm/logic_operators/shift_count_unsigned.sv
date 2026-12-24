// 11.4.10: the right operand is always treated as unsigned, even if it is signed
// and negative.
module t;
  logic [7:0] f0 = 8'hF0, x0f = 8'h0F;
  logic signed [7:0] s80 = 8'sh80;
  logic signed [1:0] count3 = 2'sb11;
  int minus1 = -1;
  initial begin
    $display("f0 >> 2'sb11: %b", f0 >> count3);
    $display("0f << 2'sb11: %b", x0f << count3);
    $display("signed 80 >>> 2'sb11: %b", s80 >>> count3);
    $display("f0 >> int -1: %b", f0 >> minus1);
    $display("0f << int -1: %b", x0f << minus1);
  end
endmodule
