// 14.16, 14.16.2: a drive of a bit or an array element, while pending, leaves the
// rest of the signal alone. The assignments made at 7 to other parts hold when the
// drives mature at 15.
module t;
  bit clk;
  logic [7:0] v = 0;
  int m[2] = '{1, 2};
  clocking cb @(posedge clk);
    output v, m;
  endclocking
  initial repeat (4) #5 clk = !clk;
  initial begin
    @(cb);
    cb.v[2] <= ##1 1;
    cb.m[1] <= ##1 9;
    #2;
    v[0] = 1;
    m[0] = 7;
    #9;
    $display("bit: %b", v);
    $display("element: %0d %0d", m[0], m[1]);
  end
endmodule
