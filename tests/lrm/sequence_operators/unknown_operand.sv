// An operand that is x does not match, and does not end the alternatives beside it.
// b is x at tick 1 and 1 at tick 2; d is 1 at tick 1.
module top;
  bit clk, a, d;
  logic b;
  int tick;
  string delays, operands;
  localparam bit [0:3] A = 4'b1000;
  localparam logic [0:3] B = 4'b0x10;
  localparam bit [0:3] D = 4'b0100;

  cover sequence (@(posedge clk) a ##[1:2] b) delays = {delays, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##1 (b or d)) operands = {operands, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 4; tick++) begin
      a = A[tick]; b = B[tick]; d = D[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("delay range:%s", delays);
    $display("or:%s", operands);
    $finish;
  end
endmodule
