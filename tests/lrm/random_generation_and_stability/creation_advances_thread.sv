// 18.14.1: creating an object or a thread takes the next random value of the
// creating thread, so what that thread draws afterwards changes. An object
// takes one value however many base classes it has.
module top;
  typedef bit [3:0][31:0] seq_t;

  class Base;
    rand int x;
  endclass

  class Derived extends Base;
    rand int y;
  endclass

  process p;
  Base    b;
  Derived d;
  seq_t   nothing, after_base, after_derived, after_thread;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  initial begin
    p = process::self();
    p.srandom(5);
    nothing = draw();
    p.srandom(5);
    b = new;
    after_base = draw();
    p.srandom(5);
    d = new;
    after_derived = draw();
    p.srandom(5);
    fork
      void'(draw());
    join
    after_thread = draw();
    void'(b.randomize());
    void'(d.randomize());
    $display("object advances the thread: %b", after_base != nothing);
    $display("derived object advances it as far: %b", after_derived == after_base);
    $display("thread advances its parent: %b", after_thread != nothing);
  end
endmodule
