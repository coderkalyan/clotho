// 13.4.4, 14.16: a function may make a clocking drive, which takes effect at the
// next clocking event.
module top;
  bit clk;
  logic v;

  clocking cb @(posedge clk);
    output v;
  endclocking

  function void drive(logic x);
    cb.v <= x;
  endfunction

  initial #5 clk = 1;

  initial begin
    #1 drive(1'b1);
    #3 $display("%0d %b", $time, v);
    #2 $display("%0d %b", $time, v);
  end
endmodule
