module top;
  logic [7:0] m [-2:1] = '{8'h11, 8'h22, 8'h33, 8'h44};
  logic [7:0] c [0:3] = '{8'h55, 8'h66, 8'h77, 8'h88};
  logic [7:0] t [2];
  logic signed [7:0] s;
  logic [7:0] u;
  logic signed [1:0] n;
  initial begin
    s = 8'hFF;
    u = 8'hFF;
    n = 2'b11;
    $display("read %h %h %h", m[s], m[u], c[n]);
    t = m[u +: 2];
    $display("slice at 255 %h %h", t[0], t[1]);
    t = c[n +: 2];
    $display("slice at -1 %h %h", t[0], t[1]);
    m[s] = 8'hDD;
    m[u] = 8'hEE;
    c[n] = 8'hEE;
    $display("blocking %h %h %h %h, %h %h %h %h",
             m[-2], m[-1], m[0], m[1], c[0], c[1], c[2], c[3]);
    m[u] <= 8'hEE;
    c[n] <= 8'hEE;
    #1;
    $display("nonblocking %h %h %h %h, %h %h %h %h",
             m[-2], m[-1], m[0], m[1], c[0], c[1], c[2], c[3]);
    t = '{8'hAA, 8'hBB};
    m[u +: 2] = t;
    c[n +: 2] = t;
    $display("slice write %h %h %h %h, %h %h %h %h",
             m[-2], m[-1], m[0], m[1], c[0], c[1], c[2], c[3]);
  end
endmodule
