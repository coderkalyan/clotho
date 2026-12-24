// 24.3.2, 6.6.1: a design net on a program port is driven and resolved in the
// reactive region set. The program sees the resolved value after #0, and the
// design process that the net wakes runs later, in the Active region.
module top;
  wire [4:0] w, y;
  assign w = 5'bzz011;
  assign y = 5'bzz011;
  p p_i(w, y);
  always @(w) if ($time > 0) $display("design w=%b", w);
endmodule

program p(inout wire [4:0] a, output wire [4:0] b);
  logic [4:0] d = 5'bzzzzz;
  assign a = d;
  assign b = d;
  initial begin
    #5 d = 5'b10zz0;
    #0 $display("program inout w=%b", top.w);
    $display("program output y=%b", top.y);
    #5;
  end
endprogram
