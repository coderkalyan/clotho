// 11.2.2, 6.22.2: slices of different sizes are fixed-size arrays of different sizes, whose
// types are not equivalent (ruling D7).
module test;
  int d[];
  int y;
  initial begin
    d = new[3];
    y = (d[0:1] == d[0:2]);
    $display("%0d", y);
  end
endmodule
