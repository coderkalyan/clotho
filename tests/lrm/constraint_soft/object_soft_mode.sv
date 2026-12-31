// constraint_mode on one contained object removes the soft constraints of that object only: first
// then decides, although second is higher (18.5.13.1, 18.9).
module t;
  class Item;
    int preferred;
    rand bit [3:0] v;
    constraint c { soft v == preferred; }
    function new(int preferred);
      this.preferred = preferred;
    endfunction
  endclass

  class Outer;
    rand Item first, second;
    constraint equal { first.v == second.v; }
  endclass

  Outer o;
  int ret;
  bit other;

  initial begin
    o = new;
    o.first = new(1);
    o.second = new(2);
    o.second.c.constraint_mode(0);
    repeat (20) begin
      ret = o.randomize();
      if (ret != 1 || o.first.v != 1 || o.second.v != 1) other = 1;
    end
    $display("returned %0d: %0d %0d, other results: %0d", ret, o.first.v, o.second.v, other);
  end
endmodule
