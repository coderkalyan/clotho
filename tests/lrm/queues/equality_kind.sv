// 11.2.2, 6.22.2(e): compared arrays shall have equivalent types, and a queue is
// not equivalent to a dynamic array.
module top;
  int q[$] = {1, 2};
  int d[] = '{1, 2};

  initial begin
    if (q == d) $display("equal");
    $display("done");
  end
endmodule
