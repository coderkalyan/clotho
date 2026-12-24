// 14.12: a default clocking in a generate block that is not instantiated does not
// count, so a parameter can select the default of each instance.
module child #(parameter bit NEG = 0) (input logic clk);
  clocking p @(posedge clk); endclocking
  clocking n @(negedge clk); endclocking
  if (NEG) begin : g
    default clocking n;
  end
  else begin : g
    default clocking p;
  end
  initial begin
    #1 ##2;
    $display("%0d NEG=%b", $time, NEG);
  end
endmodule

module t;
  bit clk;
  child #(0) c0(clk);
  child #(1) c1(clk);
  initial repeat (6) #5 clk = !clk;
endmodule
