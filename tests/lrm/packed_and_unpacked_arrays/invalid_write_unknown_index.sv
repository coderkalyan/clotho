module top;
  struct {
    logic [7:0] pre;
    logic [7:0] m [5:2];
    logic [7:0] post;
  } s;
  logic [2:0] at [4] = '{3'bxxx, 3'bzzz, 3'b01x, 3'bz11};
  int k;
  initial begin
    s.pre = 8'h77;
    s.m = '{8'h55, 8'h44, 8'h33, 8'h22};
    s.post = 8'h88;
    for (k = 0; k < 4; k++) begin
      s.m[at[k]] = 8'hFF;
      $display("%b: %h, %h %h %h %h, %h", at[k],
               s.pre, s.m[5], s.m[4], s.m[3], s.m[2], s.post);
    end
  end
endmodule
