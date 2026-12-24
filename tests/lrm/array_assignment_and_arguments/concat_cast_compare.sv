module top;
  typedef int queue_t [$];
  int q [$];
  bit same;
  initial begin
    same = q == queue_t'({});
    $display("empty: %b", same);
    q = '{1};
    same = q == queue_t'({});
    $display("one element: %b", same);
    $finish;
  end
endmodule
