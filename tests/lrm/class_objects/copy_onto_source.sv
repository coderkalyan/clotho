// 8.12 step 3: the variable is assigned after the copy is made, so it may be
// the source as well.
class C;
  int x = 1;
endclass

module top;
  C p, old;
  initial begin
    p = new;
    p.x = 2;
    old = p;
    p = new p;
    $display("copied %0d", p.x);
    p.x = 3;
    $display("old object %0d", old.x);
  end
endmodule
