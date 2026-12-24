module top;
  logic [3:0][7:0] d;
  logic [0:3][7:0] u;
  int i;
  initial begin
    d = 32'h11223344;
    u = 32'h11223344;
    i = 1;
    $display("d %h %h", d[i +: 2], d[i -: 2]);
    $display("u %h %h", u[i +: 2], u[i -: 2]);
    d[i +: 2] = 16'hAABB;
    u[i -: 2] = 16'hCCDD;
    $display("%h %h", d, u);
  end
endmodule
