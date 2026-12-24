// Equality is the only comparison of chandles.
module top;
  chandle a, b;
  bit less;
  initial begin
    less = a < b;
    $display("done");
  end
endmodule
