// 10.8, 13.5: a pattern passed to a subroutine inout is read at the call and written on return,
// member by member in the order of the pattern.
module top;
  typedef struct { int x; int y; } pair_t;
  int a = 1, b = 2;
  task automatic bump(inout pair_t p);
    p.x += 10;
    p.y += 20;
  endtask
  initial begin
    bump('{b, a});
    $display("a=%0d b=%0d", a, b);
  end
endmodule
