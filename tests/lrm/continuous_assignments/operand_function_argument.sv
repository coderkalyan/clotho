// The arguments of a function call are operands of the right-hand side.
module top;
  logic [3:0] a, b, y;
  function automatic logic [3:0] sub(input logic [3:0] p, input logic [3:0] q);
    return p - q;
  endfunction
  assign y = sub(a, b);
  initial begin
    a = 9; b = 2;
    #1 $display("y=%0d", y);
    b = 5;
    #1 $display("y=%0d", y);
    a = 8;
    #1 $display("y=%0d", y);
  end
endmodule
