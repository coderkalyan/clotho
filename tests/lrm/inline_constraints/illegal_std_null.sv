// null is not an argument of a scope randomize. Its check form has no arguments.
module t;
  bit [15:0] a = 5;
  initial begin
    $display("%0d", std::randomize(null) with { a == 5; });
  end
endmodule
