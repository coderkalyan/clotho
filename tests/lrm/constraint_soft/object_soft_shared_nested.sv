// An object with several handles takes the objects below it to its highest place: first.below is also
// third.below, which is higher than second (18.5.13.1; question 4 of soft-details).
module t;
  class Item;
    int preferred;
    rand bit [3:0] v;
    rand Item below;
    constraint c { soft v == preferred; }
    function new(int preferred);
      this.preferred = preferred;
    endfunction
  endclass

  class Outer;
    rand Item first, second, third;
    constraint equal { first.below.v == second.v; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.first = new(1);
    o.first.below = new(5);
    o.second = new(2);
    o.third = o.first;
    ret = o.randomize();
    $display("returned %0d: %0d %0d", ret, o.first.below.v, o.second.v);
  end
endmodule
