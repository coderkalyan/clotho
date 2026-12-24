// 26.2, 26.3: a property declared in a package is used by its imported name.
package p;
  property follows(a, b);
    a |=> b;
  endproperty
endpackage

module top;
  import p::follows;
  logic clk = 0, a = 1, b = 0;
  int cycle = 1;
  assert property (@(posedge clk) follows(a, b)) else $display("failed in cycle %0d", cycle);
  initial begin
    #5 clk = 1;
    #5 clk = 0; cycle = 2; a = 0; b = 1;
    #5 clk = 1;
    #5 clk = 0; cycle = 3; a = 1; b = 0;
    #5 clk = 1;
    #5 clk = 0; cycle = 4; a = 0; b = 0;
    #5 clk = 1;
    #5 $finish;
  end
endmodule
