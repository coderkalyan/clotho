module top;
  int a [0:4] = '{10, 11, 12, 13, 14};
  int t [2];
  int calls;

  function int f();
    calls = calls + 1;
    return calls;
  endfunction

  initial begin
    t = a[f() +: 2];
    $display("read: %0d call, %0d %0d", calls, t[0], t[1]);
    calls = 0;
    a[f() +: 2] = '{98, 99};
    $display("write: %0d call, %0d %0d %0d %0d %0d", calls,
             a[0], a[1], a[2], a[3], a[4]);
  end
endmodule
