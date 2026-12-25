module top;
  int a [3] = '{1, 2, 3};
  int b [3];
  logic [15:0] s [3] = '{16'h1111, 16'h2222, 16'h3333};
  logic [15:0] d [3];
  initial begin
    b = a;
    a[0] = 9;
    b[1] = 7;
    $display("source %0d %0d %0d", a[0], a[1], a[2]);
    $display("copy %0d %0d %0d", b[0], b[1], b[2]);
    d[0] = 'z;
    d = s;
    $display("over z %h %h %h", d[0], d[1], d[2]);
  end
endmodule
