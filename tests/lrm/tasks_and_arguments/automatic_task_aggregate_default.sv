module top;
  typedef struct {
    int n;
    int m;
  } record_t;
  class C;
    task fill(input bit give, output record_t r, output int a[2]);
      if (give) begin
        r.n = 7;
        r.m = 8;
        a[0] = 5;
        a[1] = 6;
      end
    endtask
  endclass
  C c = new;
  record_t v;
  int f[2];
  task automatic fill(input bit give, output record_t r, output int a[2]);
    if (give) begin
      r.n = 7;
      r.m = 8;
      a[0] = 5;
      a[1] = 6;
    end
  endtask
  initial begin
    fill(1'b1, v, f);
    $display("module first: %0d %0d, %0d %0d", v.n, v.m, f[0], f[1]);
    fill(1'b0, v, f);
    $display("module second: %0d %0d, %0d %0d", v.n, v.m, f[0], f[1]);
    c.fill(1'b1, v, f);
    $display("class first: %0d %0d, %0d %0d", v.n, v.m, f[0], f[1]);
    c.fill(1'b0, v, f);
    $display("class second: %0d %0d, %0d %0d", v.n, v.m, f[0], f[1]);
  end
endmodule
