// 20.7: dimension 1 varies slowest: unpacked dimensions come first, then
// packed ones, each from left to right. The default is dimension 1.
module top;
  logic [3:0][2:1] n [1:5][2:8];
  initial begin
    $display("default: left %0d right %0d", $left(n), $right(n));
    $display("1: left %0d right %0d", $left(n, 1), $right(n, 1));
    $display("2: left %0d right %0d", $left(n, 2), $right(n, 2));
    $display("3: left %0d right %0d", $left(n, 3), $right(n, 3));
    $display("4: left %0d right %0d", $left(n, 4), $right(n, 4));
  end
endmodule
