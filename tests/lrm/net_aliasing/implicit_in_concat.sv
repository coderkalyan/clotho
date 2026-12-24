// Undeclared identifiers inside a concatenation become scalar nets too.
module top;
  wire [1:0] bus;
  assign bus = 2'b10;
  alias bus = {hi, lo};

  initial begin
    #1 $display("hi=%b lo=%b", hi, lo);
    $finish;
  end
endmodule
