// a[p] and a[q] are the same variable exactly when p and q are equal.
module two_index_variables;
  int a[2];
  int ok;

  initial
    for (int p = 0; p < 2; p++)
      for (int q = 0; q < 2; q++) begin
        a = '{12, 30};
        ok = std::randomize(a[p]) with {
          a[p] inside {[0:50]};
          a[q] + a[p] == 40;
        };
        $display("p=%0d q=%0d ok=%0d a=%0d %0d", p, q, ok, a[0], a[1]);
      end
endmodule
