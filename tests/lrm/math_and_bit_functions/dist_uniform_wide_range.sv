// Annex N, uniform(): the width of the range is computed in double, so it may
// exceed the range of int.
module top;
  int seed, r;
  initial begin
    seed = 1;
    repeat (3) begin
      r = $dist_uniform(seed, -2000000000, 2000000000);
      $display("%0d", r);
    end
  end
endmodule
