// 20.14.2, Annex N: $dist_poisson(seed, mean); each call uses as many steps of
// the generator as its loop needs.
module top;
  int seed, r;
  initial begin
    seed = 1;
    repeat (3) begin
      r = $dist_poisson(seed, 3);
      $display("%0d seed %0d", r, seed);
    end
  end
endmodule
