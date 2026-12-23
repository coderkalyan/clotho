// 12.4: a condition is true when it has any nonzero value, not only an odd one
// or one whose low word is nonzero.
module top;
  logic [3:0]  narrow = 4'b1000;
  logic [99:0] wide   = 100'h1_0000_0000_0000_0000_0000;
  logic [99:0] zero   = '0;

  initial begin
    if (narrow) $display("narrow true"); else $display("narrow false");
    if (wide)   $display("wide true");   else $display("wide false");
    if (zero)   $display("zero true");   else $display("zero false");
  end
endmodule
