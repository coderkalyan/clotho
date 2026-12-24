// 8.5: the value parameters and local parameters of an object can be qualified
// with an instance name, and give the values of that object's class.
class Vector #(parameter int WIDTH = 7);
  parameter int DEPTH = 4;
  localparam int BITS = WIDTH * DEPTH;
endclass

module top;
  Vector #(3) v = new;
  Vector #() d = new;
  int w;
  initial begin
    w = v.WIDTH;
    $display("%0d %0d %0d", w, v.DEPTH, v.BITS);
    $display("%0d %0d %0d", d.WIDTH, d.DEPTH, d.BITS);
  end
endmodule
