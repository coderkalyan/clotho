// 20.6.1, 6.7.1: a net is named by its data type, which is logic by default.
module top;
  wire       s;
  wire [3:0] v;
  initial begin
    $display("scalar: %s", $typename(s));
    $display("vector: %s", $typename(v));
  end
endmodule
