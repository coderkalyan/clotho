// 7.10.3: push_back() never outdates a reference, however much the queue grows.
module top;
  int q[$] = {10, 20, 30};

  function automatic void grow(ref int r);
    for (int i = 0; i < 1000; i++) q.push_back(i);
    $display("holds %0d", r);
    r = 99;
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  endfunction

  initial grow(q[1]);
endmodule
