// 18.15, 18.5.8: a contained random object is randomized with the RNG of the
// object whose randomize() is called. Its own RNG plays no part and does not
// advance.
module top;
  typedef bit [3:0][31:0] seq_t;

  class Inner;
    rand int v;
    function seq_t draw();
      seq_t s;
      for (int i = 0; i < 4; i++) begin
        void'(this.randomize());
        s[i] = v;
      end
      return s;
    endfunction
  endclass

  class Outer;
    rand Inner inner;

    function new();
      inner = new;
    endfunction

    function seq_t draw();
      seq_t s;
      for (int i = 0; i < 4; i++) begin
        void'(this.randomize());
        s[i] = inner.v;
      end
      return s;
    endfunction
  endclass

  Outer o1, o2;
  seq_t a, b;

  initial begin
    o1 = new;
    o2 = new;
    o1.srandom(1);
    o2.srandom(1);
    o1.inner.srandom(7);
    o2.inner.srandom(8);
    a = o1.draw();
    b = o2.draw();
    $display("follows the outer object: %b", a == b);
    o1.inner.srandom(7);
    a = o1.inner.draw();
    o1.inner.srandom(7);
    void'(o1.randomize());
    b = o1.inner.draw();
    $display("inner RNG unchanged: %b", a == b);
  end
endmodule
