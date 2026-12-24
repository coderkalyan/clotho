// 11.4.4: if either operand is real, the other is converted to real and the
// comparison is between real values.
module t;
  real half = 0.5;
  real r = 2.5;
  int i3 = 3;
  int minus1 = -1;
  logic [31:0] ones = 32'hFFFFFFFF;
  initial begin
    $display("int 3 > 2.5: %b", i3 > r);
    $display("2.5 >= int 3: %b", r >= i3);
    $display("int -1 < 0.5: %b", minus1 < half);
    $display("unsigned ffffffff > 0.5: %b", ones > half);
  end
endmodule
