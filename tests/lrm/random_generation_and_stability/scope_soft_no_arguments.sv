// 18.12, 18.5.13, 18.5.13.1: in a call without arguments a false soft
// constraint is discarded and does not make the call fail; a false hard one
// beside it does.
module top;
  int a = 0;
  int ok;

  initial begin
    ok = std::randomize() with { soft a == 1; };
    $display("soft false: ok=%0d a=%0d", ok, a);
    ok = std::randomize() with { soft a == 0; a == 1; };
    $display("hard false: ok=%0d a=%0d", ok, a);
  end
endmodule
