// A delay and a count given by a parameter take its value in each instance. a is
// true at tick 0 and b at ticks 1, 2 and 3: a ##1 b[*1] ends at 1, a ##2 b[*2] at 3.
module counted #(parameter int N = 1) (
  input logic clk,
  input logic a,
  input logic b,
  input integer tick
);
  cover property (@(posedge clk) a ##N b[*N]) $display("N=%0d: match at %0d", N, tick);
endmodule

module top;
  logic clk = 0;
  logic a, b;
  integer tick;
  localparam bit [0:4] A = 5'b10000;
  localparam bit [0:4] B = 5'b01110;

  counted one (.clk(clk), .a(a), .b(b), .tick(tick));
  counted #(.N(2)) two (.clk(clk), .a(a), .b(b), .tick(tick));

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      a = A[tick]; b = B[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
