module top;
  typedef int queue_t [$];
  localparam int P [2:0] = '{1, 2, 3};
  function automatic queue_t pick();
    queue_t t;
    t = '{7, 8};
    return t;
  endfunction
  int da [] = P;
  int qa [$] = P;
  int dq [] = pick();
  initial begin
    $display("dynamic from fixed %0d: %0d %0d %0d", da.size(), da[0], da[1], da[2]);
    $display("queue from fixed %0d: %0d %0d %0d", qa.size(), qa[0], qa[1], qa[2]);
    $display("dynamic from queue %0d: %0d %0d", dq.size(), dq[0], dq[1]);
    $finish;
  end
endmodule
