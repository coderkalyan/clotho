// 18.8: an inactive array element is state for the constraints, while the other
// elements are solved.
class C;
  rand bit [7:0] a [3];
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.a[1] = 77;
    p.a[1].rand_mode(0);
    ok = p.randomize() with { a[0] == 5; a[2] == a[1] + 1; };
    $display("others: ok=%0d %0d %0d %0d", ok, p.a[0], p.a[1], p.a[2]);
    ok = p.randomize() with { a[1] == 8; };
    $display("inactive one: ok=%0d a[1]=%0d", ok, p.a[1]);
  end
endmodule
