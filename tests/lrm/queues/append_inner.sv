// 7.10.1: writing element $+1 of an inner queue appends to that queue only.
module top;
  int nq[$][$] = '{ '{1, 2, 3}, '{4}, '{5, 6} };

  initial begin
    nq[1][$+1] = 7;
    $display("%0d: %0d %0d", nq[1].size(), nq[1][0], nq[1][1]);
    $display("others %0d %0d of %0d", nq[0].size(), nq[2].size(), nq.size());
  end
endmodule
