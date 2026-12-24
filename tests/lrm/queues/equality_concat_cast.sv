// 10.8, 10.10: a static cast is an assignment-like context, so a concatenation cast to
// a queue type can be compared with a queue.
module top;
  typedef int row_t[$];
  row_t q;

  initial begin
    $display("empty %0d", q == row_t'({}));
    q = {1, 2};
    $display("filled %0d %0d", q == row_t'({}), q == row_t'({1, 2}));
  end
endmodule
