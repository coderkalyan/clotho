// @v.cb waits for the clocking block of the represented instance, after which
// the newly sampled value can be read.
interface bus (input logic clk);
  int d = 0;
  clocking cb @(posedge clk);
    input d;
  endclocking
endinterface

module top;
  logic c1 = 0, c2 = 0;
  bus a(c1);
  bus b(c2);
  virtual bus v;

  initial begin
    a.d = 5;
    b.d = 6;
    #10 c1 = 1;
    #5 b.d = 7;
    c2 = 1;
  end

  initial
    for (int i = 0; i < 2; i++) begin
      if (i == 0) v = a;
      else v = b;
      @(v.cb);
      $display("%0d at %0d", v.cb.d, $time);
    end
endmodule
