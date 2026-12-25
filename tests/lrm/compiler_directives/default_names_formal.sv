// A default brings no new uses of the formals (22.5.1), so the x in the default of
// y is the variable x.
`define SHOW(x, y=x) $display("%0d %0d", x, y)
module t;
  int x = 7;
  initial `SHOW(1);
endmodule
