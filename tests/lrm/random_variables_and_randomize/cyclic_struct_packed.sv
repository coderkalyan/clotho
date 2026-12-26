// A randc packed structure is one integral variable: the cycle runs over the
// values of the whole structure, so a single member may repeat.
module t;
  typedef struct packed {
    bit [5:0] a;
    bit [4:0] b;
  } pair_s;

  class C;
    randc pair_s s;
    constraint on_a { s.a inside {1, 2}; }
    constraint on_b { s.b inside {3, 4}; }
  endclass

  C c;
  bit [3:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      seen = '0;
      repeat (4) begin
        void'(c.randomize());
        if (c.s.a == 1 && c.s.b == 3) seen[0] = 1;
        if (c.s.a == 1 && c.s.b == 4) seen[1] = 1;
        if (c.s.a == 2 && c.s.b == 3) seen[2] = 1;
        if (c.s.a == 2 && c.s.b == 4) seen[3] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
