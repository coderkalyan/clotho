// 20.7: the whole value of the dimension expression counts, not its low 32 bits.
module top;
  int a[3];
  logic [32:0] d;
  initial begin
    d = 33'h0_0000_0001;
    $display("1: %0d", $size(a, d));
    d = 33'h1_0000_0001;
    $display("2**32 + 1: %0d", $size(a, d));
  end
endmodule
