// 20.14.2, Annex N: $dist_chi_square(seed, degree_of_freedom); an odd degree
// adds the square of a normal value, drawn first.
module top;
  int seed, r;
  initial begin
    seed = 1;
    r = $dist_chi_square(seed, 6);
    $display("even %0d seed %0d", r, seed);
    seed = 772999773;
    r = $dist_chi_square(seed, 5);
    $display("odd %0d seed %0d", r, seed);
  end
endmodule
