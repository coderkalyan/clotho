// 10.9, Syntax 10-5: a pattern has at least one expression; an empty queue is written {}.
module top;
  int q [$];
  initial begin
    q = '{};
    $display("%0d", q.size());
  end
endmodule
