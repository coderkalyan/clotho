// 18.12, 18.4: a packed tagged union is not a random variable.
module top;
  union tagged packed { int a; int b; } u;
  int ok;
  initial begin
    ok = std::randomize(u);
    $display("ok=%0d", ok);
  end
endmodule
