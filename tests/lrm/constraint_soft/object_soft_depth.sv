// Soft constraints of objects at different depths are ranked where the paths part: everything below
// second is higher than first, although first is less deep (18.5.13.1; question 4 of
// soft-details).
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
    rand Item first, second;
    constraint equal { first.v == second.below.v; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.first = new(1);
    o.second = new(2);
    o.second.below = new(3);
    ret = o.randomize();
    $display("returned %0d: %0d %0d %0d", ret, o.first.v, o.second.v, o.second.below.v);
  end
endmodule
