// 25.2: a concurrent assertion in an interface checks what a connected module drives.
interface hs(input logic clk);
  logic req = 0;
  logic gnt = 0;
  a_gnt: assert property (@(posedge clk) req |-> gnt)
    else $display("req without gnt at %0d", $time);
endinterface

module m(hs p);
  initial begin
    #10 p.req = 1;
    p.gnt = 1;
    #10 p.gnt = 0;
    #10 p.req = 0;
  end
endmodule

module top;
  logic clk = 0;
  hs i(clk);
  m u(.p(i));
  initial repeat (8) #5 clk = ~clk;
endmodule
