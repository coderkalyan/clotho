// Duplicate extremes yield one element (7.12.1).
module top;
  int d[] = '{4, 1, 4, 1, 2};
  int r[$];
  initial begin
    r = d.min();
    $display("min: size %0d value %0d", r.size(), r[0]);
    r = d.max();
    $display("max: size %0d value %0d", r.size(), r[0]);
  end
endmodule
