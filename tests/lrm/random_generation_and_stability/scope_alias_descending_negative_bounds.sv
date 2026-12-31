// Indices are matched by value in an array with a descending range that
// includes a negative index.
module descending_negative_bounds;
  int a[2:-1];
  int ok;

  initial begin
    a[2] = 900;
    a[1] = 21;
    a[0] = 20;
    a[-1] = 901;
    ok = std::randomize(a[-1], a[2]) with {
      foreach (a[i]) a[i] == 20 + i;
    };
    $display("ok=%0d a[2]=%0d a[1]=%0d a[0]=%0d a[-1]=%0d", ok,
             a[2], a[1], a[0], a[-1]);
  end
endmodule
