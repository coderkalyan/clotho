// Assignments that feed each other settle whatever their source order, and all of their
// updates are active events, done before an inactive (#0) event runs.
module top;
  logic [3:0] a, b, d;
  wire [3:0] c;
  assign d = c + 4'd1;
  assign c = b + 4'd1;
  assign b = a + 4'd1;
  initial begin
    #1 a = 4'd1;
    #0 $display("after #0  b=%0d c=%0d d=%0d", b, c, d);
    #1 $display("after #1  b=%0d c=%0d d=%0d", b, c, d);
    a = 4'd5;
    #0 $display("after #0  b=%0d c=%0d d=%0d", b, c, d);
    #1 $display("after #1  b=%0d c=%0d d=%0d", b, c, d);
  end
endmodule
