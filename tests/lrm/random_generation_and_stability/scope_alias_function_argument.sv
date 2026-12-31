// A random variable used as a function argument is solved before the constraint
// that contains the call (18.5.11). That applies to a[k] when it is the argument.
module function_argument;
  int a[2];
  int y;
  int ok;

  function automatic int twice(int v);
    return 2 * v;
  endfunction

  initial
    for (int k = 0; k < 2; k++) begin
      a = '{10, 50};
      y = 900;
      ok = std::randomize(a[1], y) with {
        a[1] == 4;
        y == twice(a[k]);
      };
      $display("k=%0d ok=%0d a=%0d %0d y=%0d", k, ok, a[0], a[1], y);
    end
endmodule
