// 16.12: a property may be declared in a package or in the compilation-unit
// scope. Each body uses the limit of its own scope: 4, 6, and never 9.
package pkg;
  logic [3:0] limit = 4;
  property below(x);
    x < limit;
  endproperty
endpackage

logic [3:0] limit = 6;

property below(x);
  x < limit;
endproperty

module top;
  bit clk;
  logic [3:0] limit = 9;
  logic [3:0] v;
  int t;
  bit [0:3] fail_pkg, fail_unit;

  bit [0:3][3:0] vs = 16'h3572;

  a1: assert property (@(posedge clk) pkg::below(v)) else fail_pkg[t] = 1;
  a2: assert property (@(posedge clk) below(v)) else fail_unit[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      v = vs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("package          fail %b", fail_pkg);
    $display("compilation unit fail %b", fail_unit);
  end
endmodule
