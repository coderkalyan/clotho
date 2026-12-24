// 7.10.3: an assignment to the whole queue outdates the references to its elements
// also when the value assigned is the queue itself.
module top;
  int q[$] = {10, 20, 30};

  function automatic void change(ref int r);
    q = q;
    r = 99;
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  endfunction

  initial change(q[1]);
endmodule
