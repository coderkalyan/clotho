// 23.11, 23.8, 10.3.2: a continuous assignment in a bound instance can drive a variable of
// an interface instance beside the target. The upward name BUS reaches the one in the same
// env as the target.
interface bus;
  logic [3:0] sig;
endinterface

module dut #(parameter logic [3:0] INIT = 4'h0);
  logic [3:0] v = INIT;
endmodule

module prober(input logic [3:0] in);
  assign BUS.sig = in;
endmodule

module env #(parameter logic [3:0] INIT = 4'h0);
  bus BUS();
  dut #(INIT) d();
endmodule

module top;
  env #(4'b0101) a();
  env #(4'b1010) b();
  bind dut prober p(.in(v));
  initial begin
    #1 $display("at start: %b %b", a.BUS.sig, b.BUS.sig);
    a.d.v = 4'b0011;
    #1 $display("after a change: %b %b", a.BUS.sig, b.BUS.sig);
  end
endmodule
