// A static rand variable is one variable. The constraints of all participating objects hold for it
// together, each with the state variables of its own object. Those of other objects do not count
// (18.5.8, 18.6.3; ruling 8 of completion-details).
module t;
  class Item;
    static rand bit [3:0] s;
    int lowest, highest;
    constraint c { s inside {[lowest : highest]}; }
    function new(int lowest, int highest);
      this.lowest = lowest;
      this.highest = highest;
    endfunction
  endclass

  class Outer;
    rand Item a, b;
  endclass

  Outer o;
  Item other;
  int ret;

  initial begin
    o = new;
    o.a = new(2, 6);
    o.b = new(6, 12);
    other = new(0, 3);
    ret = o.randomize();
    $display("returned %0d: s=%0d", ret, Item::s);
    $display("check of the other object returned %0d", other.randomize(null));
  end
endmodule
