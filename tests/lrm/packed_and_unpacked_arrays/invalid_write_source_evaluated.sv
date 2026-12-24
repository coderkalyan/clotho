module top;
  int a [0:3] = '{1, 2, 3, 4};
  int calls, i;

  function int f();
    calls = calls + 1;
    return 99;
  endfunction

  initial begin
    i = 9;
    a[i] = f();
    $display("%0d call, %0d %0d %0d %0d", calls, a[0], a[1], a[2], a[3]);
  end
endmodule
