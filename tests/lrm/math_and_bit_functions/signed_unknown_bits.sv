// 20.5, 11.8.4: x and z bits pass through, and an unknown sign bit is what
// $signed extends with.
module top;
  logic [3:0] v;
  logic signed [3:0] s;
  logic [7:0] w;
  initial begin
    v = 4'bx100;
    w = $signed(v);
    $display("signed x %b", w);
    v = 4'bz100;
    w = $signed(v);
    $display("signed z %b", w);
    s = 4'bx100;
    w = $unsigned(s);
    $display("unsigned x %b", w);
  end
endmodule
