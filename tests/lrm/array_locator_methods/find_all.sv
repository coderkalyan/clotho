// find returns every satisfying element, equal ones included (7.12.1).
module top;
  int q[$] = '{9, 4, 1, 9};
  int r[$];
  initial begin
    r = q.find(x) with (x > 3);
    r.sort();
    foreach (r[i]) $display("found %0d", r[i]);
  end
endmodule
