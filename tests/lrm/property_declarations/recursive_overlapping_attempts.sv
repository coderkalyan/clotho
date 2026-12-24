// 16.12.17: attempts of a recursive property that overlap are separate, and
// every one under way fails at a tick where p is false.
module top;
  bit clk;
  logic ok;
  int t;
  bit [0:7][3:0] n_fail;

  bit [0:7] oks = 8'b11101001;

  property prop_always(p);
    p and (1'b1 |=> prop_always(p));
  endproperty

  a1: assert property (@(posedge clk) prop_always(ok)) else n_fail[t]++;

  initial begin
    for (t = 0; t < 8; t++) begin
      ok = oks[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %h", n_fail);
  end
endmodule
