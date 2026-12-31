// The same call runs on a dynamic array of two sizes. The foreach visits the
// elements that exist when the call runs, and d[n-1] is a different element.
module dynamic_array_resized;
  int d[];
  int ok;

  initial
    for (int n = 2; n < 4; n++) begin
      d = new[n];
      foreach (d[i]) d[i] = 5 + i;
      d[0] = 900;
      d[n-1] = 901;
      ok = std::randomize(d[0], d[n-1]) with {
        foreach (d[i]) {
          if (i == 0) d[i] == 5;
          else d[i] == d[i-1] + 1;
        }
      };
      $display("n=%0d ok=%0d size=%0d", n, ok, d.size());
      foreach (d[i]) $display("d[%0d]=%0d", i, d[i]);
    end
endmodule
