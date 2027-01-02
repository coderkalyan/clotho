// An update in flight when the force executes is superseded by a second operand
// change during the force. The first value must never appear after the release.
module top;
  logic [7:0] a, v;
  assign #5 v = a;
  always @(v) if (v === 8'h01) $display("superseded value seen");
  initial begin
    a = 8'h00;
    #10 a = 8'h01;
    #2  force v = 8'hff;
    #1  a = 8'h02;
    #1  release v;
    #10 $display("v=%h", v);
    $finish;
  end
endmodule
