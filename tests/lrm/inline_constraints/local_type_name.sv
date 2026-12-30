// local:: can qualify a type name. Without it, the type of the object's class is found
// first (18.7.1).
module t;
  typedef bit [1:0] part_t;

  class C;
    typedef bit [3:0] part_t;
    rand bit [7:0] x, y, z;
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { x == 8'h9d; y == part_t'(x); z == local::part_t'(x); };
    $display("returned %0d: %0d %0d", ret, c.y, c.z);
  end
endmodule
