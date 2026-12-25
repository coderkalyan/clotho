// 20.7: $dimensions counts packed and unpacked dimensions, fixed-size or not;
// $unpacked_dimensions only the unpacked ones.
module top;
  logic [3:0][7:0] a;
  logic [3:0][7:0] b [2][3];
  logic [1:0]      c [][3];
  logic [1:0]      d [$];
  logic [1:0]      e [int];
  initial begin
    $display("packed %0d %0d", $dimensions(a), $unpacked_dimensions(a));
    $display("both %0d %0d", $dimensions(b), $unpacked_dimensions(b));
    $display("dynamic %0d %0d", $dimensions(c), $unpacked_dimensions(c));
    $display("queue %0d %0d", $dimensions(d), $unpacked_dimensions(d));
    $display("associative %0d %0d", $dimensions(e), $unpacked_dimensions(e));
  end
endmodule
