// 7.10.3, 13.5.2: only an assignment to the whole queue outdates references. A write
// to the element itself is seen through the reference, and one to another element
// does not disturb it.
module top;
  int q[$] = {10, 20, 30};

  function automatic void change(ref int r);
    q[0] = 5;
    q[1] = 6;
    $display("holds %0d", r);
    r = 99;
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  endfunction

  initial change(q[1]);
endmodule
