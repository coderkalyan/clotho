// An array of handles is built from instances. Writes and event controls reach
// members through an element chosen at run time.
interface bus;
  logic clk = 0;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v[2] = '{a, b};

  initial #10 a.clk = 1;
  initial #5 b.clk = 1;

  initial begin
    for (int i = 0; i < 2; i++) v[i].x = i + 5;
    $display("written %0d %0d", a.x, b.x);
    for (int i = 0; i < 2; i++) begin
      automatic int k = i;
      fork
        @(posedge v[k].clk) $display("element %0d at %0d", k, $time);
      join_none
    end
  end
endmodule
