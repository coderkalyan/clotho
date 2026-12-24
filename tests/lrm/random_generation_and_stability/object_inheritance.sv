// 18.13.3 to 18.13.5, 18.14.1: an object has one RNG, whatever the type of the
// handle through which it is seeded, and a seed set by the constructor of the
// base class holds for the whole object (18.14.3, 18.15).
module top;
  typedef bit [3:0][63:0] seq_t;

  class Base;
    rand int x;

    function new(int seed);
      srandom(seed);
    endfunction
  endclass

  class Derived extends Base;
    rand int y;

    function new(int seed);
      super.new(seed);
    endfunction

    function seq_t draw();
      seq_t s;
      for (int i = 0; i < 4; i++) begin
        void'(this.randomize());
        s[i] = {x, y};
      end
      return s;
    endfunction
  endclass

  Base    b;
  Derived d, d2;
  string  state;
  seq_t   r1, r2;

  initial begin
    d = new(200);
    d2 = new(200);
    r1 = d.draw();
    r2 = d2.draw();
    $display("seeded by the base constructor: %b", r1 == r2);
    b = d;
    d.srandom(5);
    r1 = d.draw();
    b.srandom(5);
    r2 = d.draw();
    $display("srandom through a base handle: %b", r1 == r2);
    state = b.get_randstate();
    r1 = d.draw();
    d.set_randstate(state);
    r2 = d.draw();
    $display("get_randstate through a base handle: %b", r1 == r2);
    state = d.get_randstate();
    r1 = d.draw();
    b.set_randstate(state);
    r2 = d.draw();
    $display("set_randstate through a base handle: %b", r1 == r2);
  end
endmodule
