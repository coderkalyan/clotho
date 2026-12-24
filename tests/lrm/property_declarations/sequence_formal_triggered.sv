// 16.8.1 by 16.12.18: a formal of type sequence may be the operand of triggered.
module top;
  bit clk;
  logic a, b, c;
  int t;
  bit [0:3] fail;

  bit [0:3] as = 4'b1010;
  bit [0:3] bs = 4'b0101;
  bit [0:3] cs = 4'b0110;

  sequence a_then_b;
    @(posedge clk) a ##1 b;
  endsequence

  property c_at_end(sequence s);
    s.triggered |-> c;
  endproperty

  a1: assert property (@(posedge clk) c_at_end(a_then_b)) else fail[t] = 1;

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
