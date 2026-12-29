// An inactive handle gives its object no soft priority. The object of first and third then has the
// place of first, which is below second (18.5.13.1, 18.5.8, 18.8).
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
    rand Item first, second, third;
    constraint equal { first.v == second.v; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.first = new(1);
    o.second = new(2);
    o.third = o.first;
    o.third.rand_mode(0);
    ret = o.randomize();
    $display("returned %0d: %0d %0d", ret, o.first.v, o.second.v);
  end
endmodule
