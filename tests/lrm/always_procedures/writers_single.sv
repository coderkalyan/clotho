// 9.2.2.2: the forms used in the writers_*.illegal designs are legal when no
// other process assigns the variable.
module sub(input logic [7:0] a);
  logic [7:0] y, w;

  always_comb y = a;
endmodule

module top;
  logic [7:0] a = 3;
  int i = 1;
  struct {
    int x;
    int z;
  } m [2];
  int n [3];
  int k, z;
  logic c, d;

  sub u(.a(a));

  always_comb begin
    m[0].x = 0;
    m[0].z = 0;
    m[1].x = 0;
    m[1].z = 0;
    m[i].x = a;
  end

  always_comb for (int j = 0; j < 3; j++) n[j] = a + j;

  task set();
    z = 8;
  endtask

  always_comb k = a + 4;

  initial begin
    set();
    u.w = 9;
    {c, d} = 2'b10;
    #1;
    $display("member after a variable index: %0d %0d %0d %0d",
             m[0].x, m[0].z, m[1].x, m[1].z);
    $display("loop index: %0d %0d %0d", n[0], n[1], n[2]);
    $display("task of another process: k=%0d z=%0d", k, z);
    $display("hierarchical: y=%0d w=%0d", u.y, u.w);
    $display("concatenation: c=%b d=%b", c, d);
  end
endmodule
