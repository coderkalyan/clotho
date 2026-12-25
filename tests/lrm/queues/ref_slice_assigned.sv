// 7.10.3: an assignment to a slice is not one to the entire queue, so it outdates no
// reference.
module top;
  int q[$] = {10, 20, 30};
  int p[$] = {7, 8};

  function automatic void change(ref int r);
    q[0:1] = p;
    $display("holds %0d", r);
    r = 99;
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  endfunction

  initial change(q[1]);
endmodule
