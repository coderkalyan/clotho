// 16.8.1 by 16.12.18: a formal of type sequence may stand where a sequence is
// needed, such as the antecedent of an implication.
module top;
  bit clk;
  logic a, b, c;
  int t;
  bit [0:3] fail;

  bit [0:3] as = 4'b1010;
  bit [0:3] bs = 4'b0101;
  bit [0:3] cs = 4'b0110;

  property ends_with_c(sequence s);
    s |-> c;
  endproperty

  a1: assert property (@(posedge clk) ends_with_c(a ##1 b)) else fail[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      a = as[t];
      b = bs[t];
      c = cs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
