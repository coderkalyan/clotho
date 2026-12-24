// 11.4.5: if either operand is real, the other is converted to real and the
// comparison is between real values.
module t;
  real r = 2.5;
  real r2 = 2.0;
  real big = 4294967295.0;
  int i3 = 3;
  int i2 = 2;
  logic [31:0] ones = 32'hFFFFFFFF;
  initial begin
    $display("int 3 == 2.5: %b", i3 == r);
    $display("2.5 != int 3: %b", r != i3);
    $display("int 2 == 2.0: %b", i2 == r2);
    $display("unsigned ffffffff == 4294967295.0: %b", ones == big);
  end
endmodule
