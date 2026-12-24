// 20.6.3: the operand may be a parameter of a package.
package p;
  parameter int MAX = $;
  parameter int MIN = 1;
endpackage

module top;
  initial begin
    $display("$ %b", $isunbounded(p::MAX));
    $display("number %b", $isunbounded(p::MIN));
  end
endmodule
