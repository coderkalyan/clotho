// 18.3: a subexpression without random variables may have string operands if
// its result is integral.
class C;
  string kind;
  rand bit [7:0] x;
  constraint big { (kind == "big") -> x == 200; }
  constraint small_ { (kind != "big") -> x == 2; }
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.kind = "big";
    ok = p.randomize();
    $display("ok=%0d x=%0d", ok, p.x);
    p.kind = "tiny";
    ok = p.randomize();
    $display("ok=%0d x=%0d", ok, p.x);
  end
endmodule
