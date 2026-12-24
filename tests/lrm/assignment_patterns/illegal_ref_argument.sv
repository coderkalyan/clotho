// 10.8, 13.5.2: a ref argument is not an assignment-like context and refers to a variable, so a
// pattern cannot be passed to it.
module top;
  typedef struct { int x; int y; } pair_t;
  int a = 1, b = 2;
  task automatic bump(ref pair_t p);
    p.x += 10;
  endtask
  initial begin
    bump('{a, b});
    $display("%0d %0d", a, b);
  end
endmodule
