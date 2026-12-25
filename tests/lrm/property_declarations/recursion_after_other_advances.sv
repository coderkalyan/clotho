// 16.12.17, Restriction 3: the advance in time before a recursive instance may
// come from nexttime or from an antecedent longer than a tick.
module top;
  bit clk;
  logic go, ok;
  int t;
  bit [0:4] fail_nexttime, fail_antecedent;

  bit [0:4] gos = 5'b10000;
  bit [0:4] oks = 5'b11100;

  property by_nexttime;
    ok and nexttime by_nexttime;
  endproperty

  property by_antecedent;
    ok and (1'b1 ##1 1'b1 |-> by_antecedent);
  endproperty

  a1: assert property (@(posedge clk) go |-> by_nexttime)
    else fail_nexttime[t] = 1;
  a2: assert property (@(posedge clk) go |-> by_antecedent)
    else fail_antecedent[t] = 1;

  initial begin
    for (t = 0; t < 5; t++) begin
      go = gos[t];
      ok = oks[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("nexttime   fail %b", fail_nexttime);
    $display("antecedent fail %b", fail_antecedent);
  end
endmodule
