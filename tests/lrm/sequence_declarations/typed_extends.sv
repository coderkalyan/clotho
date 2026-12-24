// 16.8.1: an actual is extended to a wider formal by its own signedness.
module top;
  bit clk;
  bit signed [3:0] sv;
  bit [3:0] uv;
  int n;

  sequence s(byte x);
    x < 0;
  endsequence

  cover property (@(posedge clk) s(sv)) $display("signed actual: match at tick %0d", n);
  cover property (@(posedge clk) s(uv)) $display("unsigned actual: match at tick %0d", n);

  initial
    for (n = 1; n <= 2; n++) begin
      sv = (n == 1) ? 4'b1111 : 4'b0111;
      uv = (n == 1) ? 4'b1111 : 4'b0111;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
