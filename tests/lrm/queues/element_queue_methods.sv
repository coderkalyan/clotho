// 7.10.2: a method called on an element that is a queue changes that element in
// place, and no other queue that was copied to or from it.
module top;
  typedef int row_t[$];
  row_t nq[$];
  row_t other[$];
  row_t row;

  initial begin
    row = {1, 2};
    nq.push_back(row);
    nq.push_back(row);
    other = nq;
    nq[0].push_back(3);
    void'(nq[1].pop_front());
    nq[1][0] = 20;
    $display("first %0d: %0d %0d %0d", nq[0].size(), nq[0][0], nq[0][1], nq[0][2]);
    $display("second %0d: %0d", nq[1].size(), nq[1][0]);
    $display("copy %0d %0d: %0d", other[0].size(), other[1].size(), other[1][1]);
    $display("source %0d", row.size());
  end
endmodule
