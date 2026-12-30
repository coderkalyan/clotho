// A dotted name that begins with this has to resolve in the object. The cfg of the object
// has no max, and that of the caller is not used.
module t;
  typedef struct { int min; } part_t;
  typedef struct { int min; int max; } whole_t;

  class C;
    rand bit [15:0] x;
    part_t cfg;
  endclass

  class Caller;
    whole_t cfg;

    function int run(C c);
      return c.randomize() with { x == this.cfg.max; };
    endfunction
  endclass

  C c;
  Caller caller;
  initial begin
    c = new;
    caller = new;
    $display("%0d", caller.run(c));
  end
endmodule
