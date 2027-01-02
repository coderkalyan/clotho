// Forcing one element of an unpacked array, selected by a variable index,
// leaves the delayed assignment to the other element in effect. A later change
// of the index does not move the force.
module top;
  int i;
  logic [7:0] a, b;
  logic [7:0] m [2];
  assign #5 m[0] = a;
  assign #5 m[1] = b;
  initial begin
    a = 8'h01;
    b = 8'h02;
    i = 0;
    #10 force m[i] = 8'hff;
    #1  i = 1;
    #9  a = 8'h11;
    b = 8'h22;
    #10 $display("forced %h %h", m[0], m[1]);
    release m[0];
    #10 $display("released %h %h", m[0], m[1]);
    $finish;
  end
endmodule
