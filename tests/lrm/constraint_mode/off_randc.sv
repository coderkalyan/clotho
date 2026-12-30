// With no active constraint, four calls go through all four values of x once
// (18.4.2), including the two that block low excludes.
class A;
  randc bit [1:0] x;
  constraint low { x < 2; }
endclass

module top;
  A a;
  int ok;
  bit [3:0] seen;
  initial begin
    a = new;
    a.low.constraint_mode(0);
    ok = 0;
    seen = 0;
    repeat (4) begin
      ok += a.randomize();
      seen[a.x] = 1;
    end
    $display("ok=%0d seen=%b", ok, seen);
    $finish;
  end
endmodule
