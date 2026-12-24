// 16.14: a concurrent assertion in a generate block exists once per generated block.
module top;
  bit clk;
  bit [1:0] v;

  for (genvar i = 0; i < 2; i++) begin : g
    assert property (@(posedge clk) v[i])
    else $display("%0d bit %0d fails", $time, i);
  end

  task tick(bit [1:0] vv);
    v = vv;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    tick(2'b11);
    tick(2'b10);
    tick(2'b01);
  end
endmodule
