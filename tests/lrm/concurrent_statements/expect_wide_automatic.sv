// 16.17: an automatic variable keeps its full width in the property; only bit 99 differs here.
module top;
  bit clk;
  logic [99:0] data;

  task automatic wait_for(logic [99:0] value);
    expect (@(posedge clk) ##[1:2] data == value)
      $display("%0d pass", $time);
    else
      $display("%0d fail", $time);
  endtask

  task tick(logic [99:0] v);
    data = v;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial wait_for({1'b1, 99'd5});

  initial begin
    tick(100'd0);
    tick(100'd5);
    tick({1'b1, 99'd5});
  end
endmodule
