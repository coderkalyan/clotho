// An array of gates drives the bits of one variable. Forcing the variable
// overrides every gate, and the release restores every gate's output.
module top;
  logic [3:0] a, v;
  buf #5 g[3:0](v, a);
  initial begin
    a = 4'b0000;
    #10 force v = 4'b1010;
    #10 a = 4'b0101;
    #10 $display("forced v=%b", v);
    release v;
    #1  $display("restored v=%b", v);
    #9  a = 4'b1010;
    #10 $display("driven v=%b", v);
    $finish;
  end
endmodule
