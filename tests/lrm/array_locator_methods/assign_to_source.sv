// The result is complete before it replaces the array it was taken from (7.12.1).
module top;
  int q[$] = '{5, 1, 6, 2};
  initial begin
    q = q.find(x) with (x > 3);
    q.sort();
    foreach (q[i]) $display("left %0d", q[i]);
  end
endmodule
