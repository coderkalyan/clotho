// 16.12, F.7: a property is also recursive when it instantiates itself in an
// actual argument of another property.
module top;
  bit clk;
  logic go, ok;
  int t;
  bit [0:5] fail;

  bit [0:5] gos = 6'b100000;
  bit [0:5] oks = 6'b011100;

  property ok_and(property q);
    ok and q;
  endproperty

  property always_ok_after;
    1'b1 |=> ok_and(always_ok_after);
  endproperty

  a1: assert property (@(posedge clk) go |-> always_ok_after)
    else fail[t] = 1;

  initial begin
    for (t = 0; t < 6; t++) begin
      go = gos[t];
      ok = oks[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
