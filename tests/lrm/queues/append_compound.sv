// 11.4.1, 7.10.1: q[$+1] += 5 is q[$+1] = q[$+1] + 5. The read gives the value of
// a nonexistent int element, 0, and the write appends.
module top;
  int q[$] = {4};

  initial begin
    q[$+1] += 5;
    $display("%0d: %0d %0d", q.size(), q[0], q[1]);
  end
endmodule
