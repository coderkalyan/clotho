// An object is the container of the objects that its own handles refer to, also if it is contained
// itself: item is higher than item.below (18.5.13.1).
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
    rand Item item;
    constraint equal { item.v == item.below.v; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.item = new(1);
    o.item.below = new(2);
    ret = o.randomize();
    $display("returned %0d: %0d %0d", ret, o.item.v, o.item.below.v);
  end
endmodule
