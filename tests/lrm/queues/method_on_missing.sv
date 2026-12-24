// 7.10.1: a method that updates a nonexistent inner queue is a write to an invalid
// index. It is ignored, with a warning, and creates no element.
module top;
  int nq[$][$] = '{ '{1} };

  initial begin
    nq[5].push_back(2);
    $display("%0d: %0d: %0d", nq.size(), nq[0].size(), nq[0][0]);
  end
endmodule
