// 10.9, Syntax 10-5: the multiplier shall be a constant expression, even for a queue.
module top;
  int n = 3;
  int q [$];
  initial begin
    q = '{n{7}};
    $display("%0d", q.size());
  end
endmodule
