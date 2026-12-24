// 19.11.3: automatic bins overlap only where they have the same range: 4 bins of 4 values
// and 2 bins of 8 are 6 bins of the type.
module t;
  bit [3:0] a;
  int c, n;
  real r;
  covergroup ga (int abm);
    type_option.merge_instances = 1;
    option.auto_bin_max = abm;
    cp: coverpoint a;
  endgroup
  ga gv1 = new(4);
  ga gv2 = new(2);
  initial begin
    gv1.sample();
    r = ga::cp::get_coverage(c, n);
    $display("%0d of %0d %0.2f", c, n, r);
    gv2.sample();
    r = ga::cp::get_coverage(c, n);
    $display("%0d of %0d %0.2f", c, n, r);
  end
endmodule
