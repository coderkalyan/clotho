// 20.6.2: $bits returns an integer, which is signed and 32 bits wide, whether
// the size is known at elaboration or not.
module top;
  logic [7:0] v;
  int         q[$];
  initial begin
    $display("fixed: difference %0d", $bits(v) - 10);
    $display("fixed: negative %0d", ($bits(v) - 10) < 0);
    $display("fixed: width %0d", $bits($bits(v)));
    $display("queue: difference %0d", $bits(q) - 1);
    $display("queue: negative %0d", ($bits(q) - 1) < 0);
    $display("queue: width %0d", $bits($bits(q)));
  end
endmodule
