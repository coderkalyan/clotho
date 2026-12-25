// uwire nets may be aliased: the alias is not a driver, and the limit of one
// driver holds for each bit of a vector.
module top;
  uwire [1:0] v;
  uwire a, b;
  assign a = 1'b1;
  assign b = 1'b0;
  alias v = {a, b};

  initial begin
    #1 $display("v=%b", v);
    $finish;
  end
endmodule
