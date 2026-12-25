// 7.12.2, 11.4.4: shortreal elements are compared as real values.
module top;
  shortreal q[$] = '{3.0, -1.5, 0.5, -4.0, 2.0};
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
