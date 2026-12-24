// 7.10: in a queue of queues, each select has the $ of the queue it selects from.
module top;
  int nq[$][$] = '{ '{1, 2, 3}, '{4}, '{5, 6} };

  initial begin
    $display("first row %0d", nq[0][$]);
    $display("last row %0d", nq[$][$]);
  end
endmodule
