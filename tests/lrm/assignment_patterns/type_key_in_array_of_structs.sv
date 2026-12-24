// 10.9.1: type keys of an array of structures descend into each structure.
module top;
  struct { int a; time b; } v [2];
  initial begin
    v = '{int:5, time:7};
    $display("%0d %0d %0d %0d", v[0].a, v[0].b, v[1].a, v[1].b);
  end
endmodule
