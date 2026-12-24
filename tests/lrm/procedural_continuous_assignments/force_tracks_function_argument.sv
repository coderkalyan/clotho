// 10.6, 4.9.2: force a = b + f(c) follows c, a net that appears only as a function
// argument.
module top;
  logic [3:0] a = 4'd0;
  logic [3:0] b = 4'd1;
  logic [3:0] d = 4'd2;
  wire [3:0] c;

  assign c = d;

  function automatic logic [3:0] f(input logic [3:0] x);
    return x + 4'd3;
  endfunction

  initial begin
    #1 force a = b + f(c);
    #1 $display("start: %0d", a);
    d = 4'd4;
    #1 $display("c changed: %0d", a);
    b = 4'd2;
    #1 $display("b changed: %0d", a);
  end
endmodule
