// External blocks rank among the ordinary blocks of the class by the places of their prototypes: first
// is lower than second, and third is higher (18.5.13.1). The prototypes have the implicit form
// (18.5.1).
module t;
  class C;
    rand bit [3:0] x, y;
    constraint first;
    constraint second { soft x == 2; soft y == 2; }
    constraint third;
  endclass

  constraint C::first { soft x == 1; }
  constraint C::third { soft y == 3; }

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d x=%0d y=%0d", ret, c.x, c.y);
  end
endmodule
