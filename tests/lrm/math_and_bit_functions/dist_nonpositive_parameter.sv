// 20.14.2, Annex N: a mean, degree of freedom or k_stage that is not above 0
// gives 0 and leaves the seed as it is. $dist_erlang checks only k_stage, so
// its mean enters the computation as it is.
module top;
  int seed, zero, negative, r;
  initial begin
    zero = 0;
    negative = -5;
    seed = 1;
    r = $dist_exponential(seed, negative);
    $display("exponential %0d seed %0d", r, seed);
    seed = 1;
    r = $dist_poisson(seed, negative);
    $display("poisson %0d seed %0d", r, seed);
    seed = 772999773;
    r = $dist_chi_square(seed, negative);
    $display("chi_square %0d seed %0d", r, seed);
    seed = 1;
    r = $dist_t(seed, zero);
    $display("t %0d seed %0d", r, seed);
    seed = 1;
    r = $dist_erlang(seed, zero, 10);
    $display("erlang k_stage %0d seed %0d", r, seed);
    seed = 1;
    negative = -1000;
    r = $dist_erlang(seed, 2, negative);
    $display("erlang mean %0d seed %0d", r, seed);
  end
endmodule
