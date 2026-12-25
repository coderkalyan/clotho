// 18.14.1, 18.15: only randomize() uses the RNG of an object. $urandom and
// std::randomize in its methods draw from the calling thread.
module top;
  typedef bit [3:0][31:0] seq_t;

  class R;
    rand int x;

    function seq_t draw();
      seq_t s;
      for (int i = 0; i < 4; i++) begin
        void'(this.randomize());
        s[i] = x;
      end
      return s;
    endfunction

    function seq_t from_urandom();
      seq_t s;
      for (int i = 0; i < 4; i++) s[i] = $urandom;
      return s;
    endfunction

    function seq_t from_scope();
      seq_t s;
      int   v;
      for (int i = 0; i < 4; i++) begin
        void'(std::randomize(v));
        s[i] = v;
      end
      return s;
    endfunction
  endclass

  process p;
  R       o;
  seq_t   a, b;

  initial begin
    p = process::self();
    o = new;
    p.srandom(5);
    a = o.from_urandom();
    p.srandom(5);
    b = o.from_urandom();
    $display("$urandom follows the thread: %b", a == b);
    p.srandom(5);
    a = o.from_scope();
    p.srandom(5);
    b = o.from_scope();
    $display("std::randomize follows the thread: %b", a == b);
    o.srandom(9);
    a = o.draw();
    o.srandom(9);
    void'(o.from_urandom());
    void'(o.from_scope());
    b = o.draw();
    $display("object unchanged: %b", a == b);
  end
endmodule
