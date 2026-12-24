// 16.14, 16.3, 9.3.5: a labelled assertion is a scope in the hierarchical name of its actions; an
// unnamed one creates none, whatever name the tool gives it. Each action runs at a tick of its own.
module sub(input logic clk, input logic [2:0] n);
  p1: cover property (@(posedge clk) n == 1) $display("labelled pass %m");
  cover property (@(posedge clk) n == 2) $display("unnamed pass %m");
  f1: assert property (@(posedge clk) n != 3) else $display("labelled fail %m");
  assert property (@(posedge clk) n != 4) else $display("unnamed fail %m");

  always @(posedge clk) begin : pblk
    assert property (@(posedge clk) n != 5) else $display("unnamed in a block %m");
    a2: assert property (@(posedge clk) n != 6) else $display("labelled in a block %m");
  end
endmodule

module top;
  bit clk;
  bit [2:0] n;

  sub u(clk, n);

  initial
    for (int i = 1; i <= 6; i++) begin
      n = i;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
