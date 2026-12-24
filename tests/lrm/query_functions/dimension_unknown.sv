// 20.7, 7.4.5: a dimension with an x or z bit selects none, so the result is x.
module top;
  int a[3];
  logic [1:0] d;
  initial begin
    $display("constant x: %0d", $size(a, 1'bx));
    d = 2'bx1;
    $display("variable, x bit: %0d", $size(a, d));
    d = 2'bz1;
    $display("variable, z bit: %0d", $size(a, d));
  end
endmodule
