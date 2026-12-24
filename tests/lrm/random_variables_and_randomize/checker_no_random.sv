// 18.11.1: randomize() of a class without random variables assigns nothing and
// returns whether the constraints hold.
class C;
  int a = 1;
  int b = 2;
  constraint lt { a < b; }
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize();
    $display("ok=%0d a=%0d b=%0d", ok, p.a, p.b);
    p.a = 5;
    ok = p.randomize();
    $display("ok=%0d a=%0d b=%0d", ok, p.a, p.b);
  end
endmodule
