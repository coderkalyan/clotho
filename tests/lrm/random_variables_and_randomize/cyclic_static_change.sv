// A static randc variable is randomized through two objects whose constraints
// permit different values. Each switch of object is a constraint change, even
// though the constraint within each object stays the same.
module t;
  class C;
    static randc bit [9:0] y;
    int limit;
    constraint below { y < limit; }
  endclass

  C a, b;
  bit [3:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    a = new;
    b = new;
    a.limit = 4;
    b.limit = 3;
    repeat (50) begin
      void'(a.randomize());
      void'(b.randomize());
      void'(a.randomize());
      seen = '0;
      repeat (3) begin
        void'(b.randomize());
        seen[b.y] = 1;
      end
      if (seen != 4'b0111) ok = 0;
    end
    verdict("new cycle", ok);
  end
endmodule
