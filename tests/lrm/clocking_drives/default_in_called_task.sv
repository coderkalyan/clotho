// 14.12: a ## uses the default clocking of the scope it is written in, here the
// interface that declares the task, not that of the calling module.
interface bus(input logic clk);
  default clocking cb @(posedge clk); endclocking
  task two_cycles();
    ##2;
  endtask
endinterface

module t;
  bit clk;
  default clocking cb @(negedge clk); endclocking
  bus b(clk);
  initial repeat (8) #5 clk = !clk;
  initial begin
    b.two_cycles();
    $display("in the interface: %0d", $time);
    ##2;
    $display("in the module: %0d", $time);
  end
endmodule
