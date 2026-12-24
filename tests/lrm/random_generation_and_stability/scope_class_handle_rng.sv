// 18.14.2, 18.15: std::randomize on a class handle draws from the calling
// thread. The object's own RNG plays no part and does not advance.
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
  endclass

  process p;
  R       o;
  seq_t   a, b;

  function automatic seq_t by_scope();
    seq_t s;
    for (int i = 0; i < 4; i++) begin
      void'(std::randomize(o));
      s[i] = o.x;
    end
    return s;
  endfunction

  initial begin
    p = process::self();
    o = new;
    o.srandom(7);
    p.srandom(5);
    a = by_scope();
    o.srandom(8);
    p.srandom(5);
    b = by_scope();
    $display("follows the thread: %b", a == b);
    o.srandom(9);
    a = o.draw();
    o.srandom(9);
    void'(by_scope());
    b = o.draw();
    $display("object's RNG unchanged: %b", a == b);
  end
endmodule
