// 6.20.7, A.8.4 footnote 47: $ has no value outside a queue select, not even in
// the argument of a method of a queue.
module top;
  int q[$] = {1, 2, 3};

  initial begin
    q.delete($);
    $display("%0d", q.size());
  end
endmodule
