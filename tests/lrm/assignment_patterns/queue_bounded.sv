// 7.10.5: the elements of a pattern beyond the bound of a queue are discarded with a warning.
module top;
  int q [$:1];
  initial begin
    q = '{1, 2, 3};
    $display("size=%0d: %0d %0d", q.size(), q[0], q[1]);
  end
endmodule
