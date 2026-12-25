// 11.2.2, 6.22.2(e): the bound is not part of type equivalence, so queues with
// different bounds, or none, can be compared.
module top;
  int q[$] = {1, 2};
  int b[$:3] = {1, 2};
  int c[$:7] = {1, 5};

  initial begin
    $display("unbounded %0d", q == b);
    $display("bounded %0d", b == c);
  end
endmodule
