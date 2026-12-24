// 7.10.3: push_front() on a full bounded queue deletes the highest-numbered element,
// so a reference to that element becomes outdated. The deletion gives a warning.
module top;
  int q[$:2] = {10, 20, 30};

  function automatic void change(ref int r);
    q.push_front(5);
    $display("holds %0d", r);
    r = 99;
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  endfunction

  initial change(q[2]);
endmodule
