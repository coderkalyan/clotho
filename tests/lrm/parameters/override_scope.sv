// 23.10.2, 23.9: names in an override belong to the instantiating module, not the instantiated one.
module child;
  parameter int W = 1, X = 2;
endmodule
module top;
  parameter int W = 10;
  child #(.X(W + 1)) a();
  child #(.W(W + 1), .X(W)) b();
  initial begin
    $display("%0d %0d", a.W, a.X);
    $display("%0d %0d", b.W, b.X);
  end
endmodule
