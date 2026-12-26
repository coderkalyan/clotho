// The cycle continues when a state variable changes but the permitted values
// stay the same, or when it is changed and restored between two calls.
module t;
  class C;
    randc bit [1:0] x;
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
    c = new;
    repeat (50) begin
      seen = '0;
      for (int i = 0; i < 4; i++) begin
        c.limit = 2;
        c.limit = 4 + i % 2;
        void'(c.randomize());
        seen[c.x] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
