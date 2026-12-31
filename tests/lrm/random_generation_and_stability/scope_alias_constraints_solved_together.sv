// a[k], a[i], a[i-1] and a[2] refer to shared arguments in separate constraints,
// which must all hold for one set of values. a[2] fixes the earlier elements.
module constraints_solved_together;
  int a[3] = '{900, 901, 902};
  int total = 903;
  int k = 2;
  int ok;

  initial begin
    ok = std::randomize(a[0], a[1], a[2], total) with {
      total == a[0] + a[1] + a[2];
      foreach (a[i]) if (i > 0) a[i] == a[i-1] + 7;
      a[k] == 20;
    };
    $display("ok=%0d a=%0d %0d %0d total=%0d", ok, a[0], a[1], a[2], total);
  end
endmodule
