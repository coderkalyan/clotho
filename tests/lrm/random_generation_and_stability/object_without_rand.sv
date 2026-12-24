// 18.14.1: every object has an RNG, also one whose class declares no random
// variable. randomize(x) uses it to randomize an ordinary property (18.11).
module top;
  class Plain;
    bit [127:0] x;
  endclass

  Plain       o;
  string      state;
  bit [127:0] a, second, b, c, d;

  initial begin
    o = new;
    o.srandom(5);
    state = o.get_randstate();
    void'(o.randomize(x));
    a = o.x;
    void'(o.randomize(x));
    second = o.x;
    o.srandom(5);
    void'(o.randomize(x));
    b = o.x;
    o.set_randstate(state);
    void'(o.randomize(x));
    c = o.x;
    o.srandom(6);
    void'(o.randomize(x));
    d = o.x;
    $display("second call differs: %b", a != second);
    $display("same seed repeats: %b", a == b);
    $display("set_randstate repeats: %b", a == c);
    $display("another seed differs: %b", a != d);
  end
endmodule
