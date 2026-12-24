// 11.4.5: === and !== on whole arrays match x and z literally and never give x.
module test;
  logic [3:0] a[];
  logic [3:0] b[];
  initial begin
    a = new[2];
    b = new[2];
    a[0] = 4'b0x1z;
    a[1] = 4'd1;
    b[0] = 4'b0x1z;
    b[1] = 4'd1;
    $display("%b %b", a === b, a !== b);
    b[0] = 4'b0010;
    $display("%b %b", a === b, a !== b);
  end
endmodule
