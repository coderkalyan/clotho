// Every kind of target waits for the second edge, all its parts together.
module t;
  typedef struct { int x, y; } S;
  bit clk = 0;
  real r = 0.0, r_src = 1.5;
  logic [3:0] p = 4'h0, q = 4'h0;
  logic [7:0] c_src = 8'h23;
  S u = '{0, 0}, u_src = '{4, 5};
  int a [0:1] = '{0, 0}, a_src [0:1] = '{6, 7};
  logic [131:0] w = 132'h0, w_src = {4'ha, 124'h0, 4'h5};
  task show(string tag);
    $display("%s real=%0.2f", tag, r);
    $display("%s concat=%h %h", tag, p, q);
    $display("%s struct=%0d %0d", tag, u.x, u.y);
    $display("%s array=%0d %0d", tag, a[0], a[1]);
    $display("%s wide=%h %h", tag, w[131:128], w[3:0]);
  endtask
  initial begin
    r <= repeat (2) @(posedge clk) r_src;
    {p, q} <= repeat (2) @(posedge clk) c_src;
    u <= repeat (2) @(posedge clk) u_src;
    a <= repeat (2) @(posedge clk) a_src;
    w <= repeat (2) @(posedge clk) w_src;
    r_src = 2.5;
    c_src = 8'h99;
    u_src = '{9, 9};
    a_src = '{9, 9};
    w_src = 132'h0;
    #1 clk = 1;
    #1 show("edge 1");
    clk = 0;
    #1 clk = 1;
    #1 show("edge 2");
  end
endmodule
