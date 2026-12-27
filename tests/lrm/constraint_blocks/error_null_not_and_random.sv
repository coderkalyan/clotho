// The null handle h is an evaluation error inside `&&` with the random term y == 3, so the
// conjunction is an error, and negation of an error is an error (18.5.12, Figure 18-3). randomize()
// returns 0 and y keeps 7.
module t;
  class H;
    int v = 1;
  endclass

  class C;
    rand bit [3:0] y;
    H h;
    constraint k { !((h.v == 1) && (y == 3)); }
  endclass

  initial begin
    C c = new;
    int ok;
    c.y = 7;
    ok = c.randomize();
    $display("%0d %0d", ok, c.y);
  end
endmodule
