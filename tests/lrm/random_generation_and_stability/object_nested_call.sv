// 18.14.3, 18.6.2: calls of randomize() in one object are independent of those in
// others, also when the hooks of a contained object make them in the middle of a
// call. Each object continues its own sequence.
module top;
  typedef bit [3:0][2:0][31:0] outer_seq_t;
  typedef bit [7:0][31:0] other_seq_t;

  class Other;
    rand int v;
  endclass

  class Inner;
    rand int v;
    Other other = new;
    bit nest;
    other_seq_t nested;
    int n;
    function void draw_other();
      void'(other.randomize());
      nested[n] = other.v;
      n++;
    endfunction
    function void pre_randomize();
      if (nest) draw_other();
    endfunction
    function void post_randomize();
      if (nest) draw_other();
    endfunction
  endclass

  class Outer;
    rand int x;
    rand Inner inner = new;
    rand int y;
    function outer_seq_t draw();
      outer_seq_t s;
      for (int i = 0; i < 4; i++) begin
        void'(this.randomize());
        s[i] = {x, inner.v, y};
      end
      return s;
    endfunction
  endclass

  Outer       o;
  outer_seq_t outer_alone, outer_nested;
  other_seq_t other_alone;

  initial begin
    o = new;
    o.srandom(1);
    outer_alone = o.draw();
    o.inner.other.srandom(3);
    for (int i = 0; i < 8; i++) begin
      void'(o.inner.other.randomize());
      other_alone[i] = o.inner.other.v;
    end
    o.srandom(1);
    o.inner.other.srandom(3);
    o.inner.nest = 1;
    outer_nested = o.draw();
    $display("nested calls: %0d", o.inner.n);
    $display("outer object: %b", outer_nested == outer_alone);
    $display("other object: %b", o.inner.nested == other_alone);
  end
endmodule
