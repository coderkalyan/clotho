// 16.14.6: each execution in one time step queues its own instance, for every kind of statement.
module t;
  bit clk;
  bit ok = 1;
  int kind;
  always @(posedge clk) begin
    kind = kind + 1;
    repeat (2)
      case (kind)
        1: assert property (ok) $display("assert"); else $display("fail");
        2: assume property (!ok) $display("pass"); else $display("assume");
        3: cover property (ok) $display("cover");
      endcase
  end
  initial begin
    #10 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #10 $finish;
  end
endmodule
