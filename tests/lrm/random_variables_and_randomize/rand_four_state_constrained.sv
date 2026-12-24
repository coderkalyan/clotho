// 18.3: a 4-state rand variable that holds x is solved to the 2-state value the
// constraints ask for.
class C;
  rand logic [7:0] v;
  rand integer n;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize() with { v == 8'h5a; n == -3; };
    $display("ok=%0d v=%h n=%0d", ok, p.v, p.n);
  end
endmodule
