// 18.11.1, 18.7: randomize(null) also checks the inline constraints of the call.
class C;
  rand bit [7:0] x;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.x = 3;
    ok = p.randomize(null) with { x == 3; };
    $display("holds: ok=%0d x=%0d", ok, p.x);
    ok = p.randomize(null) with { x == 4; };
    $display("fails: ok=%0d x=%0d", ok, p.x);
  end
endmodule
