// One event control waits on whichever instance the handle represents by then.
interface bus;
  logic clk = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial repeat (3) begin
    #10 a.clk = 1;
    #10 a.clk = 0;
  end

  initial begin
    #25 b.clk = 1;
    #20 b.clk = 0;
  end

  initial
    for (int i = 0; i < 3; i++) begin
      if (i == 1) v = b;
      else v = a;
      @(posedge v.clk) $display("%0d", $time);
    end
endmodule
