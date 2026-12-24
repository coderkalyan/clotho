// A pending assignment to one bit leaves bits written during the delay alone.
module t;
  logic [3:0] v = 4'b0000, w = 4'b0000;
  initial v[0] = #5 1'b1;
  initial begin
    w[0] <= #5 1'b1;
    w[1] <= #5 1'b1;
  end
  initial begin
    #2 v[3] = 1'b1;
    w[3] = 1'b1;
    #2 $display("t=4 blocking %b", v);
    $display("t=4 nonblocking %b", w);
    #2 $display("t=6 blocking %b", v);
    $display("t=6 nonblocking %b", w);
  end
endmodule
