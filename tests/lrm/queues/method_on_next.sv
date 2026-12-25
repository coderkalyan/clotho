// 7.10.1: a method that updates inner queue $+1 is a write to a legal index, so it
// creates that queue.
module top;
  int nq[$][$] = '{ '{1} };

  initial begin
    nq[$+1].push_back(2);
    $display("%0d: %0d: %0d", nq.size(), nq[1].size(), nq[1][0]);
  end
endmodule
