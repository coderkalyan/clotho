// The type of an array variable includes its unpacked dimensions.
module top;
  int fixed [2:1];
  int dyn [];
  var type(fixed) fixed_copy;
  var type(dyn) dyn_copy;
  initial begin
    fixed = '{10, 20};
    fixed_copy = fixed;
    $display("fixed %0d %0d %0d", $left(fixed_copy), fixed_copy[2], fixed_copy[1]);
    dyn = '{1, 2, 3};
    dyn_copy = dyn;
    $display("dynamic %0d %0d", dyn_copy.size(), dyn_copy[2]);
  end
endmodule
