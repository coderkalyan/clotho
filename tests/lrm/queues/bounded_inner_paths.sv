// 7.10.5, 6.22.2(e): bounded queues that are elements of a queue keep their bound on
// every path that writes them, with a warning when elements are discarded.
module top;
  int nq[$][$:2];
  int wide[$][$] = '{ '{1, 2, 3, 4}, '{5, 6, 7, 8, 9} };
  int longer[$] = {1, 2, 3, 4, 5};

  initial begin
    nq.push_back(longer);
    $display("pushed %0d: %0d %0d %0d", nq[0].size(), nq[0][0], nq[0][1], nq[0][2]);
    nq[0] = {7, 8, 9};
    nq[0].push_back(10);
    $display("pushed onto %0d: %0d %0d %0d", nq[0].size(), nq[0][0], nq[0][1], nq[0][2]);
    nq[0] = longer;
    $display("assigned %0d: %0d %0d %0d", nq[0].size(), nq[0][0], nq[0][1], nq[0][2]);
    nq = wide;
    $display("whole %0d: %0d %0d, %0d %0d", nq.size(), nq[0].size(), nq[1].size(), nq[0][2],
             nq[1][2]);
  end
endmodule
