// 11.3, Syntax 11-1: a reduction operator can follow a binary operator; the two
// are separate operators, and ^~ is one operator, not ^ of ~.
module t;
  logic [3:0] two = 4'b0010, three = 4'b0011, ones = 4'b1111, zero = 4'b0000;
  logic [3:0] seven = 4'b0111, one = 4'b0001;
  initial begin
    $display("0010 & &1111: %b", two & &ones);
    $display("0010 | |0000: %b", two | |zero);
    $display("0010 ^ ^0111: %b", two ^ ^seven);
    $display("0011 & ~&0111: %b", three & ~&seven);
    $display("^~0001: %b", ^~one);
    $display("^(~0001): %b", ^(~one));
  end
endmodule
