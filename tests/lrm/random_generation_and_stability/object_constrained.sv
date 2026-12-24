// 18.13.3, 18.15: the RNG of an object also determines the values chosen under a
// constraint.
module top;
  typedef bit [3:0][31:0] seq_t;

  class R;
    rand int x;
    constraint positive { x > 0; }
    function seq_t draw();
      seq_t s;
      for (int i = 0; i < 4; i++) begin
        void'(this.randomize());
        s[i] = x;
      end
      return s;
    endfunction
  endclass

  R     o;
  seq_t a, b, c;

  initial begin
    o = new;
    o.srandom(5);
    a = o.draw();
    o.srandom(5);
    b = o.draw();
    o.srandom(6);
    c = o.draw();
    $display("same seed repeats: %b", a == b);
    $display("another seed differs: %b", a != c);
  end
endmodule
