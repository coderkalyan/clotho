// 9.2.2.2.1: the list holds what the block reads anywhere, not what its last
// execution happened to read.
module top;
  logic sel = 1;
  int a, b, y;

  always_comb begin
    if (sel) y = a;
    else y = b;
    if ($time > 0) $display("run at %0d", $time);
  end

  initial #1 b = 5;
endmodule
