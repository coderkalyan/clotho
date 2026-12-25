// 7.12.2, 7.6: fixed-size arrays of either direction are ordered from the left bound.
module top;
  int a[2:5] = '{40, 10, 30, 20};
  int b[5:2] = '{40, 10, 30, 20};
  function automatic void show(string label);
    $display("%s [2:5]: %0d %0d %0d %0d", label, a[2], a[3], a[4], a[5]);
    $display("%s [5:2]: %0d %0d %0d %0d", label, b[5], b[4], b[3], b[2]);
  endfunction
  initial begin
    a.reverse();
    b.reverse();
    show("reverse");
    a.sort();
    b.sort();
    show("sort");
    a.rsort();
    b.rsort();
    show("rsort");
  end
endmodule
