// A condition that reads a[k] uses the new value when a[k] is the argument, and
// the value from before the call when it is not (18.5.6, 18.5.12).
module element_in_condition;
  int a[2];
  int y;
  int ok;

  initial
    for (int k = 0; k < 2; k++) begin
      a = '{50, 50};
      y = 900;
      ok = std::randomize(a[1], y) with {
        a[1] == 3;
        if (a[k] > 10) y == 1; else y == 2;
      };
      $display("k=%0d ok=%0d a=%0d %0d y=%0d", k, ok, a[0], a[1], y);
    end
endmodule
