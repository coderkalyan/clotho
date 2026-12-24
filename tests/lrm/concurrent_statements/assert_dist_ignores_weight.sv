// 16.14.2: in an assert, dist is equivalent to inside and the weights, even 0, are ignored.
module top;
  bit clk;
  bit [1:0] v;

  task tick(bit [1:0] vv);
    v = vv;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  assert property (@(posedge clk) v dist {0 := 0, [2:3] := 1})
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);

  initial begin
    tick(0);
    tick(1);
    tick(3);
  end
endmodule
