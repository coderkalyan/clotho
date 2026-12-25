// 9.4.2.2, example 5: an index variable on the left-hand side is waited for,
// the variable that it indexes is not.
module top;
  logic [7:0] y = 0;
  logic [2:0] a = 0;
  logic en = 0;

  always @* begin
    y = 8'hff;
    y[a] = !en;
    $display("ran at %0d", $time);
  end

  initial begin
    #1 a = 3;
    #1 y = 8'h00;
    #1 en = 1;
  end
endmodule
