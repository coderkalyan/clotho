// 10.3.3, 28.16: a net delay postpones what an undelayed driver applies to the net, with
// its three values selected by the net's transition; also for a driver in a child module.
module source(output wire o, input wire i);
  assign o = i;
endmodule

module top;
  logic a = 0, b = 0;
  wire #(7, 4, 9) w;
  wire #5 u;
  assign w = a;
  source s(u, b);
  always @(w) if ($time >= 100) $display("%0d w=%b", $time, w);
  always @(u) if ($time >= 100) $display("%0d u=%b", $time, u);
  initial begin
    #100 a = 1;
    #20 a = 0;
    #20 a = 1'bz;
    #20 a = 1'bx;
    #20 b = 1;
    #20 $finish;
  end
endmodule
