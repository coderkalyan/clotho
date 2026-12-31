// Between two contained objects the place of the handle decides first. The rank of a derived class
// counts only inside one object, so second.c is higher than first.d (18.5.13.1, the example with
// p2.a2 above p1.b1).
module t;
  class Item;
    rand bit [3:0] v;
    constraint c { soft v == 2; }
  endclass

  class Special extends Item;
    constraint d { soft v == 1; }
  endclass

  class Outer;
    rand Special first;
    rand Item second;
    constraint equal { first.v == second.v; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.first = new;
    o.second = new;
    ret = o.randomize();
    $display("returned %0d: %0d %0d", ret, o.first.v, o.second.v);
  end
endmodule
