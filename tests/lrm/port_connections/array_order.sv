// 23.3.3.5, 7.6: elements of unpacked array ports correspond left to left,
// whatever the direction of the two ranges.
module child(input var logic [3:0] p[0:2], output logic [3:0] q[2:0]);
  assign q[2] = 4'hA;
  assign q[1] = 4'hB;
  assign q[0] = 4'hC;
endmodule

module top;
  logic [3:0] a[3:1];
  logic [3:0] r[0:2];
  child c(a, r);

  initial begin
    a[3] = 4'h1;
    a[2] = 4'h2;
    a[1] = 4'h3;
    #1 $display("in %h %h %h", c.p[0], c.p[1], c.p[2]);
    $display("out %h %h %h", r[0], r[1], r[2]);
  end
endmodule
