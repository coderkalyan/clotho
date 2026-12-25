// 20.5, 11.2.1: the conversion functions are allowed in constant expressions
// and are evaluated at elaboration.
module top;
  logic [$rtoi(7.9):0] v;
  localparam real I = $itor(7) / 2;
  localparam logic [63:0] B = $realtobits(1.5);
  localparam real R = $bitstoreal(64'h4004000000000000);
  localparam int S = $signed(4'b1100);
  localparam logic [7:0] U = $unsigned(-4'sd4);
  initial begin
    $display("rtoi width %0d", $bits(v));
    $display("itor %0.3f", I);
    $display("realtobits %h", B);
    $display("bitstoreal %0.3f", R);
    $display("signed %0d", S);
    $display("unsigned %h", U);
  end
endmodule
