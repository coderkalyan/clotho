// 10.10, 10.8, 7.10.2.7: in a concatenation for a queue of queues, a queue of int is
// one element and a queue of queues is as many as it has. A pushed item may itself
// be a concatenation.
module top;
  typedef int row_t[$];
  row_t nq[$];
  row_t row;

  initial begin
    row = {1, 2};
    nq = {row};
    nq = {nq, row, nq};
    nq.push_back({3, 4, 5});
    nq.push_back({});
    $write("%0d:", nq.size());
    for (int i = 0; i < nq.size(); i++) begin
      $write(" (");
      for (int j = 0; j < nq[i].size(); j++) $write(" %0d", nq[i][j]);
      $write(" )");
    end
    $write("\n");
  end
endmodule
