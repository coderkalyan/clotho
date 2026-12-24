// Intra-assignment event controls can wait on members through a handle.
interface bus;
  logic clk = 0;
  int d = 1;
endinterface

module top;
  bus b();
  virtual bus v = b;
  int r;

  initial repeat (3) begin
    #10 b.clk = 1;
    #10 b.clk = 0;
  end

  initial begin
    #5 b.d = 2;
    #10 b.d = 3;
  end

  initial begin
    r = @(posedge v.clk) v.d;
    $display("%0d at %0d", r, $time);
    r = repeat (2) @(posedge v.clk) v.d;
    $display("%0d at %0d", r, $time);
  end
endmodule
