// 7.10, 6.20.7: in a queue select $ is the index of the last element at that
// moment.
module top;
  int q[$] = {10, 20, 30, 40};

  initial begin
    $display("last %0d", q[$]);
    q.push_back(50);
    $display("after push %0d", q[$]);
    q[$] = 55;
    $display("written %0d: %0d %0d", q.size(), q[3], q[4]);
  end
endmodule
