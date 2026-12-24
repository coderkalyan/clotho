// The inputs of a top-level module take their default values.
module top(input wire [3:0] a = 4'h9, input var logic b = 1'b1);
  initial begin
    #1;
    $display("net %h", a);
    $display("variable %b", b);
  end
endmodule
