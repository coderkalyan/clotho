// F.4: a part-select of a formal is legal whatever its actual, and uses the formal's range.
module top;
  bit clk;
  logic [1:0] p, q;
  int n;

  // Bits 0 and 1 are the leftmost ones, which p supplies.
  sequence s(logic [0:3] x);
    x[0:1] == 2'b11;
  endsequence

  cover property (@(posedge clk) s({p, q})) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 2; n++) begin
      p = (n == 1) ? 2'b11 : 2'b00;
      q = (n == 1) ? 2'b00 : 2'b11;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
