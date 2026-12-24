// A match item can be attached to b[->1], and the result repeated with [*2]. b is
// true at ticks 1 and 3.
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:4] A = 5'b10000;
  localparam bit [0:4] B = 5'b01010;
  localparam bit [0:4] C = 5'b00001;

  property p;
    int v;
    @(posedge clk) a ##1 (b[->1], v = 1)[*2] ##1 c;
  endproperty

  cover property (p) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
