// 20.7: the functions return an integer, which is signed and 32 bits wide.
module top;
  int q[$];
  logic [7:0] v;
  initial begin
    $display("last index of an empty queue is negative %0d", $right(q) < 0);
    $display("size - 1 is negative %0d", $size(q) - 1 < 0);
    $display("constant difference %0d", $size(v) - 10);
    $display("width %0d", $bits($size(v)));
  end
endmodule
