// 23.3.3, 7.6: packed vectors correspond by significance, whatever the indices
// their ranges give to the bits.
module child(input wire [0:3] p, output wire [0:3] q, inout wire [0:3] r);
  assign q[0] = 1'b1;
  assign q[1:3] = 3'b000;
  assign r[0] = 1'b1;
endmodule

module top;
  wire [7:4] a = 4'b1000;
  wire [7:4] w;
  wire [7:4] t;
  child c(a, w, t);

  initial begin
    #1 $display("input %b %b", c.p[0], c.p[3]);
    $display("output %b", w);
    $display("inout %b", t);
  end
endmodule
