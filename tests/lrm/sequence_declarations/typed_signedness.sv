// 16.8.1: a reference to a typed formal has the signedness of the formal, not of the actual.
module top;
  bit clk;
  bit [7:0] v;
  int n;

  sequence s(byte x);
    x < 0;
  endsequence

  cover property (@(posedge clk) s(v)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 3; n++) begin
      v = (n == 1) ? 8'hFF : (n == 2) ? 8'h7F : 8'h80;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
