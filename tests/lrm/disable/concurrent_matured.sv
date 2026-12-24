// An instance that has matured is not affected by any disable (16.14.6.4). Both
// mature at 5 and wait for their clocks; a1 is disabled itself, a2 through the
// outermost scope of its procedure.
module top;
  bit clk1, clk2;

  initial begin : p
    #5;
    a1: assert property (@(posedge clk1) 1'b0) else $display("a1 failed");
    a2: assert property (@(posedge clk2) 1'b0) else $display("a2 failed");
    #100;
  end

  initial begin
    #7 disable p.a1;
    #1 disable p;
    #2 clk1 = 1;
    #10 clk2 = 1;
  end
endmodule
