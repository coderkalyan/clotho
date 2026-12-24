// 4.4.2.6, 4.5: a program process woken by a design event runs in the Reactive
// region, after the design's nonblocking updates of that time slot.
module top;
  logic clk = 1'b0;
  logic a = 1'b0;

  initial begin
    #1;
    a <= 1'b1;
    clk = 1'b1;
  end

  program p;
    initial begin
      @(posedge clk);
      $display("a=%b", a);
    end
  endprogram
endmodule
