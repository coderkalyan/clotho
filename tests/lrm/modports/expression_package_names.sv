// 25.5, 25.5.4: a modport expression can use the constants and types of a package.
package pkg;
  localparam int HI = 3;
  typedef logic [1:0] two_t;
endpackage

interface bus;
  logic [7:0] r = 8'hab;
  modport mp (input .C(r[pkg::HI:0]), .T(pkg::two_t'(r)));
endinterface

module show (bus.mp p);
  initial begin
    #1 $display("package constant: %b", p.C);
    $display("package type: %b", p.T);
  end
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
