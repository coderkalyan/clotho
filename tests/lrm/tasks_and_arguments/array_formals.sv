module top;
  logic [3:0][7:0] p, q[1:0], r[1:0];
  task mix(input [3:0][7:0] a, b[1:0], output [3:0][7:0] y[1:0]);
    y[1] = a ^ b[0];
    y[0] = b[1];
  endtask
  initial begin
    p = 32'h000000ff;
    q[1] = 32'h11111111;
    q[0] = 32'h22222222;
    mix(p, q, r);
    $display("%h %h", r[1], r[0]);
  end
endmodule
