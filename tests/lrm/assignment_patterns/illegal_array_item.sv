// 10.10.1: an item of an array pattern shall be an element; an array is not spliced into the result.
module top;
  int q [$] = '{1, 2};
  initial begin
    q = '{q, 3};
    $display("%0d", q.size());
  end
endmodule
