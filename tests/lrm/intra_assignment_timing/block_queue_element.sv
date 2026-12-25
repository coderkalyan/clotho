// q[$] names the last element when the delay ends, not when it starts.
module t;
  int q [$] = '{1, 2};
  int src = 9;
  initial begin
    q[$] = #5 src;
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  end
  initial begin
    #2 q.push_back(3);
    src = 8;
  end
endmodule
