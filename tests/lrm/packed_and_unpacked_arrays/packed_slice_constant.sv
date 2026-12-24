module top;
  logic [3:0][7:0] d;
  logic [0:3][7:0] u;
  initial begin
    d = 32'h11223344;
    u = 32'h11223344;
    $display("%h %h", d[2:1], u[1:2]);
    $display("%h", d[1:0] + 16'd1);
    d[3:2] = 16'hAABB;
    u[2:3] = 16'hCCDD;
    $display("%h %h", d, u);
  end
endmodule
