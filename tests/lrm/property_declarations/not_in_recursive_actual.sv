// 16.12.17, Restriction 1 is about negating a recursive property: "not" may be
// applied to another property that is passed to a recursive one.
module top;
  bit clk;
  logic go, bad;
  int t;
  bit [0:3] fail;

  bit [0:3] gos  = 4'b1000;
  bit [0:3] bads = 4'b0010;

  property prop_always(property p);
    p and (1'b1 |=> prop_always(p));
  endproperty

  a1: assert property (@(posedge clk) go |-> prop_always(not bad))
    else fail[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      go = gos[t];
      bad = bads[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
