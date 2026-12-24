// 7.8.7: assigning to one element of a nonexistent fixed-size array element
// allocates the whole array, the rest at its default.
module top;
  int f[string][3];
  initial begin
    f["x"][1] = 7;
    $display("%0d %0d %0d", f["x"][0], f["x"][1], f["x"][2]);
    $display("num %0d", f.num());
  end
endmodule
