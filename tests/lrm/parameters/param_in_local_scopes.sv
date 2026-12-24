// 6.20.4: parameter may be written for localparam in $unit, a package, a class and a generate block.
parameter int UNIT = 1;
package pkg;
  parameter int PK = 2;
endpackage
class C;
  parameter int CL = 3;
endclass
module top;
  if (1) begin : g
    parameter int GEN = 4;
  end
  initial $display("%0d %0d %0d %0d", UNIT, pkg::PK, C::CL, g.GEN);
endmodule
