// 7.12.2, 11.4.4: real elements are compared as real values.
module top;
  real q[$] = '{1.7, 1.4, -0.5, 1.2, -2.2};
  function automatic void show(string label);
    $write("%s:", label);
    foreach (q[i]) $write(" %.1f", q[i]);
    $display;
  endfunction
  initial begin
    q.sort();
    show("sort");
    q.rsort();
    show("rsort");
  end
endmodule
