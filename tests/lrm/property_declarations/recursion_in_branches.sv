// 16.12.17: recursive instances may stand in different branches with different
// actuals: beats count up from 0, a retry starts again at 0, last ends.
module top;
  bit clk;
  logic go, valid, retry, last;
  logic [3:0] data;
  int t;

  bit [0:14] gos    = 15'b100000000010000;
  bit [0:14] valids = 15'b010111011101111;
  bit [0:14] retrys = 15'b000010000000100;
  bit [0:14] lasts  = 15'b000000001000000;
  bit [0:14][3:0] datas = 60'h707120712570112;

  property beats(local input int i);
    valid[->1]
    |->
    (
      (data == i)
      and
      (
        if (retry)
          (1'b1 |=> beats(0))
        else if (!last)
          (1'b1 |=> beats(i + 1))
      )
    );
  endproperty

  a1: assert property (@(posedge clk) go |=> beats(0))
    else $display("failed at tick %0d", t);

  initial begin
    for (t = 0; t < 15; t++) begin
      go = gos[t];
      valid = valids[t];
      retry = retrys[t];
      last = lasts[t];
      data = datas[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("done");
  end
endmodule
