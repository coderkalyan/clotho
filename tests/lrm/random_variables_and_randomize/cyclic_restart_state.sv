// A new value of a state variable that permits other values starts a new cycle.
module t;
  class C;
    randc bit [9:0] x;
    int limit;
    constraint below { x < limit; }
  endclass

  C c;
  bit [3:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (50) begin
      c = new;
      c.limit = 4;
      void'(c.randomize());
      c.limit = 3;
      seen = '0;
      repeat (3) begin
        void'(c.randomize());
        seen[c.x] = 1;
      end
      if (seen != 4'b0111) ok = 0;
    end
    verdict("new limit", ok);
  end
endmodule
