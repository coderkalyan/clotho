// 7.4.5, 11.5.2: the index counts with all its bits and its sign: it is not cut to 32 or
// 64 bits, an x bit anywhere makes it invalid, and a narrow signed index can be negative.
module test;
  logic [7:0] d[];
  bit [7:0] bd[];
  logic [127:0] w;
  logic signed [1:0] s;
  logic [1:0] u;

  task try_wide(string name);
    $display("%s read %h %h", name, d[w], bd[w]);
    d[w] = 8'hff;
    bd[w] = 8'hff;
    $display("%s kept %h %h", name, d[1], bd[1]);
  endtask

  initial begin
    d = new[4];
    bd = new[4];
    for (int i = 0; i < 4; i++) begin
      d[i] = 8'h20 + i;
      bd[i] = 8'h20 + i;
    end
    w = 128'h1_0000_0001;
    try_wide("33 bits");
    w = 128'h1_0000_0000_0000_0001;
    try_wide("65 bits");
    w = 128'd1;
    w[100] = 1'bx;
    try_wide("x bit");
    w = 128'd2;
    $display("in range %h %h", d[w], bd[w]);
    s = -2'sd1;
    $display("signed read %h %h", d[s], bd[s]);
    d[s] = 8'hff;
    bd[s] = 8'hff;
    $display("signed kept %h %h", d[3], bd[3]);
    u = 2'b11;
    $display("unsigned %h %h", d[u], bd[u]);
  end
endmodule
