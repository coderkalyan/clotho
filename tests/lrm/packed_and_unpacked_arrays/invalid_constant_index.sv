module top;
  logic [7:0] m [0:3] = '{8'h11, 8'h22, 8'h33, 8'h44};
  bit [7:0] b [0:3] = '{8'h55, 8'h66, 8'h77, 8'h88};
  initial begin
    $display("4-state %h %h %h", m[4], m[-1], m[1'bx]);
    $display("2-state %h %h %h", b[4], b[-1], b[1'bx]);
    $display("bit of a word %b %b", m[4][0], b[-1][0]);
    m[4] = 8'hFF;
    m[-1] = 8'hFF;
    m[1'bx] = 8'hFF;
    b[4] = 8'hFF;
    b[-1] = 8'hFF;
    b[1'bx] = 8'hFF;
    $display("blocking %h %h %h %h, %h %h %h %h",
             m[0], m[1], m[2], m[3], b[0], b[1], b[2], b[3]);
    m[4] <= 8'hFF;
    m[-1] <= 8'hFF;
    m[1'bx] <= 8'hFF;
    b[4] <= 8'hFF;
    b[-1] <= 8'hFF;
    b[1'bx] <= 8'hFF;
    #1;
    $display("nonblocking %h %h %h %h, %h %h %h %h",
             m[0], m[1], m[2], m[3], b[0], b[1], b[2], b[3]);
  end
endmodule
