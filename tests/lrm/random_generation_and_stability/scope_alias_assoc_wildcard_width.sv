// With a wildcard index type, equal values of different widths select the same
// element (7.8.1).
module assoc_wildcard_width;
  int w[*];
  bit [63:0] k;
  int ok;

  initial
    for (int n = 1; n < 3; n++) begin
      k = n;
      w[4'd1] = 25;
      w[4'd2] = 30;
      ok = std::randomize(w[4'd1]) with {
        w[4'd1] inside {[0:50]};
        w[4'd1] + w[k] == 40;
      };
      $display("k=%0d ok=%0d num=%0d w=%0d %0d", k, ok, w.num(),
               w[4'd1], w[4'd2]);
    end
endmodule
