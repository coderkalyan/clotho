// A method call after the with clause applies to the result (7.12).
module top;
  int q[$] = '{7, 2, 7, 9, 2};
  int r[$];
  initial begin
    r = q.find(x) with (x > 5).unique;
    r.sort();
    foreach (r[i]) $display("value %0d", r[i]);
  end
endmodule
