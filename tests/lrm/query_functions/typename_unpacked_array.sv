// 20.6.1 d, g: one $ stands for the name of an anonymous unpacked array, and
// its ranges follow.
module top;
  int         a[4];
  int         b[3:0];
  int         c[2][3];
  logic [7:0] d[0:9];
  initial begin
    $display("size only: %s", $typename(a));
    $display("descending: %s", $typename(b));
    $display("two dimensions: %s", $typename(c));
    $display("vector elements: %s", $typename(d));
  end
endmodule
