// 10.6.2, 23.3.1, 25.9: a force of a package variable overrides writes from another
// top-level module and from a package function. A force of an interface variable affects
// only the instance named: the other top-level module still writes its own instance, here
// through a virtual interface.
package pkg;
  logic [7:0] n = 8'd0;

  function void bump();
    n = n + 8'd1;
  endfunction
endpackage

interface cell_if;
  logic [7:0] q = 8'd0;
endinterface

module top_a;
  cell_if i ();

  initial begin
    #1 force pkg::n = 8'd170;
    force i.q = 8'd99;
    #1 i.q = 8'd3;
    #2 $display("package variable forced: %0d", pkg::n);
    $display("interface variable forced: %0d", i.q);
    #1 release pkg::n;
    #4 $display("package variable released: %0d", pkg::n);
  end
endmodule

module top_b;
  logic clk = 1'b0;

  cell_if i ();
  virtual cell_if vi;

  always @(posedge clk) pkg::n <= pkg::n + 8'd1;

  initial begin
    // While pkg::n is forced: from 1 to 5.
    vi = i;
    #2 clk = 1'b1;
    #1 pkg::bump();
    vi.q = 8'd7;
    clk = 1'b0;
    #2 $display("other top's interface variable: %0d", i.q);
    // After the release.
    #1 clk = 1'b1;
    #1 pkg::bump();
  end
endmodule
