module top;
  bit [3:0][7:0] d;
  bit [0:3][7:0] u;
  initial begin
    d = 32'h11223344;
    u = 32'h11223344;
    $display("d %h %h %h %h", d[3], d[2], d[1], d[0]);
    $display("u %h %h %h %h", u[0], u[1], u[2], u[3]);
    d[2] = 8'hAA;
    u[2] = 8'hBB;
    $display("%h %h", d, u);
  end
endmodule
