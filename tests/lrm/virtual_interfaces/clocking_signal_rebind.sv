// A process blocked on a clocking block input stays with the instance the handle
// represented when the wait began.
interface bus (input logic clk);
  logic d = 0;
  clocking cb @(posedge clk);
    input d;
  endclocking
endinterface

module top;
  logic clk = 0;
  bus a(clk);
  bus b(clk);
  virtual bus v = a;

  initial begin
    #10 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
  end

  initial begin
    #12;
    @(v.cb.d);
    $display("%0d", $time);
  end

  initial begin
    #13 v = b;
    #4 b.d = 1;
    #6 a.d = 1;
  end
endmodule
