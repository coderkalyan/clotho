// 16.12.17, F.7, Restriction 3: a cycle needs an advance in time somewhere, not
// at each instance. Here a is required from tick 0 and b from tick 1.
module top;
  bit clk;
  logic go, a, b;
  int t;
  bit [0:4] fail;

  bit [0:4] gos = 5'b10000;
  bit [0:4] as  = 5'b11111;
  bit [0:4] bs  = 5'b01100;

  property a_then_both;
    a and (1'b1 |=> both_on);
  endproperty

  property both_on;
    b and a_then_both;
  endproperty

  a1: assert property (@(posedge clk) go |-> a_then_both) else fail[t] = 1;

  initial begin
    for (t = 0; t < 5; t++) begin
      go = gos[t];
      a = as[t];
      b = bs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
