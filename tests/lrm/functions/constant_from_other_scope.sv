// 13.4.3, 11.2.1: a constant function may be declared in a package or in $unit, and
// be called wherever a constant expression is required.
package p;
  function int twice(int a);
    return a * 2;
  endfunction
endpackage

function int next(int a);
  return a + 1;
endfunction

module top;
  localparam int A = p::twice(4);
  localparam int B = next(4);
  logic [p::twice(4)-1:0] a;

  initial begin
    $display("package %0d", A);
    $display("unit %0d", B);
    $display("range %0d", $bits(a));
    $display("replication %b", {next(1){1'b1}});
  end
endmodule
