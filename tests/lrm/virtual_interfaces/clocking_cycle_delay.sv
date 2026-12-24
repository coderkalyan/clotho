// The cycle delay of a drive counts cycles of the target's own clocking block.
interface bus (input logic clk);
  int q = 0;
  clocking cb @(posedge clk);
    output q;
  endclocking
endinterface

module top;
  logic c1 = 0, c2 = 0;
  bus a(c1);
  bus b(c2);
  virtual bus v;

  initial repeat (3) begin
    #10 c1 = 1;
    #10 c1 = 0;
  end

  initial repeat (6) begin
    #5 c2 = 1;
    #5 c2 = 0;
  end

  initial begin
    v = b;
    @(v.cb);
    v.cb.q <= ##2 7;
    #19 $display("at %0d: %0d", $time, b.q);
    #2 $display("at %0d: %0d", $time, b.q);
  end
endmodule
