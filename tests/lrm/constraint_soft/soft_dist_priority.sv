// A soft dist has the priority of its place, like any other soft constraint: the later one prevails,
// whichever of the two is the dist (18.5.13, 18.5.13.1).
module t;
  class C;
    rand bit [3:0] x, y;
    constraint c {
      soft x dist {1 := 1};
      soft x == 3;
      soft y == 3;
      soft y dist {1 := 1};
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d x=%0d y=%0d", ret, c.x, c.y);
  end
endmodule
