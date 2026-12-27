// A variable alone as a constraint holds when it is nonzero, and `!x` holds when it is zero (18.5).
// For a 2-bit x, `x;` holds for 1, 2 and 3, and `!x;` holds for 0 only.
module t;
  class C;
    rand bit [1:0] x;
    constraint k { x; }
  endclass

  class D;
    rand bit [1:0] x;
    constraint k { !x; }
  endclass

  initial begin
    C c = new;
    D d = new;
    bit [3:0] seen;
    int r;
    for (int i = 0; i < 200; i++) begin
      r = c.randomize();
      if (r) seen[c.x] = 1;
    end
    $display("%b", seen);
    r = d.randomize();
    $display("%0d %0d", r, d.x);
  end
endmodule
