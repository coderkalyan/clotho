// Among contained objects, the one whose handle is declared later has the higher soft priority. The
// order in which the objects are created does not count (18.5.13.1).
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

  initial begin
    o = new;
    o.second = new(2);
    o.first = new(1);
    ret = o.randomize();
    $display("returned %0d: %0d %0d", ret, o.first.v, o.second.v);
  end
endmodule
