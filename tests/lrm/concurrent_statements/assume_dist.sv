// 16.14.2: an assumption with a distribution holds when the value is in the set; the weights, even
// 0, are only for biasing.
module top;
  bit clk;
  bit [1:0] v;

  task tick(bit [1:0] vv);
    v = vv;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  assume property (@(posedge clk) v dist {0 := 0, 1 := 60})
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);

  initial begin
    tick(0);
    tick(2);
    tick(1);
  end
endmodule
