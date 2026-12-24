// 16.8.1 by 16.12.18: a formal of type event takes an event expression with its
// edge; a formal of a data type may be the signal of an edge in the body.
module top;
  bit clk;
  logic v;
  int t;
  bit [0:3] fail_pos, fail_neg, fail_signal;

  bit [0:3] at_pos = 4'b1011;
  bit [0:3] at_neg = 4'b0110;

  property holds_at(x, event e);
    @(e) x;
  endproperty

  property holds_at_rise(x, logic c);
    @(posedge c) x;
  endproperty

  a1: assert property (holds_at(v, posedge clk)) else fail_pos[t] = 1;
  a2: assert property (holds_at(v, negedge clk)) else fail_neg[t] = 1;
  a3: assert property (holds_at_rise(v, clk)) else fail_signal[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      v = at_pos[t];
      #5 clk = 1;
      #1 v = at_neg[t];
      #4 clk = 0;
      #5;
    end
    $display("posedge clk fail %b", fail_pos);
    $display("negedge clk fail %b", fail_neg);
    $display("clk         fail %b", fail_signal);
  end
endmodule
