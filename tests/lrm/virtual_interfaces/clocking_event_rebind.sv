// A process blocked on @(v.cb) stays with the clocking block it found when the
// wait began.
interface bus (input logic clk);
  logic d = 0;
  clocking cb @(posedge clk);
    input d;
  endclocking
endinterface

module top;
  logic c1 = 0, c2 = 0;
  bus a(c1);
  bus b(c2);
  virtual bus v = a;

  initial begin
    @(v.cb);
    $display("%0d", $time);
  end

  initial begin
    #1 v = b;
    #1 c2 = 1;
    #1 c1 = 1;
  end
endmodule
