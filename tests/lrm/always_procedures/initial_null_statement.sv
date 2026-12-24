// 9.2, Syntax 9-1: initial takes statement_or_null. An always procedure takes a
// statement, which may be a timing control followed by a null statement.
module top;
  logic clk = 0;

  initial ;

  always @(posedge clk) ;

  initial begin
    #1 clk = 1;
    #1 $display("done");
  end
endmodule
