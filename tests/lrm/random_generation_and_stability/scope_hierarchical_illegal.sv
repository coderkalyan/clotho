// 18.12: the function randomizes variables of the current scope, not ones named through the
// hierarchy.
module sub;
  int x;
endmodule
module top;
  sub u1();
  int ok;
  initial begin
    ok = std::randomize(u1.x);
    $display("ok=%0d", ok);
  end
endmodule
